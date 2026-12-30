"""Qualify the stock EXIF thumbnail against crop and teleconverter framing."""
from hashlib import sha256
from io import BytesIO
import json
import struct

import numpy as np
from PIL import Image
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.outcomes import manual_focus, select_choice
from tools.walkthroughs.framing.size import choose_size

QUALITIES = ((0, 'FINE'), (4, 'RAW'), (2, 'FINE+RAW'))
CASES = (
    (1, '65:24', 0, 'OFF', False, True),
    (4, '3:2', 1, '35mm', True, False),
    (1, '65:24', 1, '35mm', True, True),
)
NATIVE_ASPECT_CASES = (
    (3, '16:9', (4896, 2760)),
    (8, '1:1', (3264, 3264)),
)
FOUR_THREE_50MM_SIZE = (2432, 1824)
RAW_PREVIEW_DIMENSIONS = {
    1: (1920, 712),
    3: (1920, 1280),
    4: (1920, 1280),
    5: (1712, 1280),
    8: (1920, 1280),
}


def _thumbnail(payload):
    """Return the JPEG stored in EXIF IFD1 and its encoded dimensions."""
    assert payload[:2] == b'\xff\xd8'
    cursor = 2
    while cursor + 4 <= len(payload) and payload[cursor:cursor + 2] == b'\xff\xe1':
        length, = struct.unpack_from('>H', payload, cursor + 2)
        segment = payload[cursor + 4:cursor + 2 + length]
        if segment.startswith(b'Exif\0\0'):
            tiff = segment[6:]
            order = '<' if tiff[:2] == b'II' else '>'

            def ifd(offset):
                count, = struct.unpack_from(order + 'H', tiff, offset)
                entries = {tag: value for tag, _, _, value in (
                    struct.unpack_from(order + 'HHII', tiff, offset + 2 + 12 * i)
                    for i in range(count))}
                next_ifd, = struct.unpack_from(order + 'I', tiff, offset + 2 + 12 * count)
                return entries, next_ifd

            first, = struct.unpack_from(order + 'I', tiff, 4)
            _, thumbnail_ifd = ifd(first)
            assert thumbnail_ifd, 'EXIF has no thumbnail IFD'
            entries, _ = ifd(thumbnail_ifd)
            start, length = entries[0x0201], entries[0x0202]
            thumbnail = tiff[start:start + length]
            with Image.open(BytesIO(thumbnail)) as image:
                image.load()
                dimensions = image.size
            return thumbnail, dimensions
        cursor += 2 + length
    raise AssertionError('JPEG has no EXIF APP1 thumbnail')


def _frame(payload, aspect=None):
    with Image.open(BytesIO(payload)) as image:
        image.load()
        if aspect is not None:
            # Native RAW previews retain a 3:2 raster. Compare the capture
            # field within it, without applying XMP or changing its pixels.
            width, height = image.size
            numerator, denominator = aspect
            field_width = min(width, height * numerator // denominator)
            field_height = min(height, width * denominator // numerator)
            left, top = (width - field_width) // 2, (height - field_height) // 2
            image = image.crop((left, top, left + field_width, top + field_height))
        pixels = np.asarray(image.convert('RGB'), dtype=np.uint8).mean(axis=2)
    threshold = (float(np.percentile(pixels, 10)) + float(pixels.max())) / 2
    target = pixels > threshold
    rows, columns = np.nonzero(target)
    assert len(rows) > pixels.size // 100, 'Centered target missing from image'
    bounds = (int(columns.min()), int(rows.min()), int(columns.max()) + 1,
              int(rows.max()) + 1)
    height, width = pixels.shape
    row_means, column_means = pixels.mean(axis=1), pixels.mean(axis=0)
    active_threshold = max(3.0, float(np.percentile(row_means, 90)) * .15)
    active_rows = np.flatnonzero(row_means > active_threshold)
    active_columns = np.flatnonzero(column_means > active_threshold)
    active = (int(active_columns.min()), int(active_rows.min()),
              int(active_columns.max()) + 1, int(active_rows.max()) + 1)
    active_width, active_height = active[2] - active[0], active[3] - active[1]
    return dict(dimensions=(width, height), target_bounds=bounds,
                target_fraction=( (bounds[2] - bounds[0]) / width,
                                  (bounds[3] - bounds[1]) / height),
                active_bounds=active,
                active_aspect=active_width / active_height,
                active_center_error=((active[0] + active[2] - width) / (2 * width),
                                     (active[1] + active[3] - height) / (2 * height)),
                active_target_fraction=((bounds[2] - bounds[0]) / active_width,
                                        (bounds[3] - bounds[1]) / active_height),
                center_error=((float(columns.mean()) - (width - 1) / 2) / width,
                              (float(rows.mean()) - (height - 1) / 2) / height),
                sha256=sha256(payload).hexdigest())


def _choose(camera, guide, key, index, label):
    item = ref(menu='ui_shooting_menu_node', key=key)
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step(f'Choose {label}'):
        select_choice(camera, index)
    camera.press('menu')


@walkthrough('Prepare a centered target for thumbnail framing', role='test')
def target_ready(camera, guide):
    pixels = np.full((3264, 4896, 3), 32, dtype=np.uint8)
    pixels[1592:1672, 1648:3248] = 224
    pixels[1132:2132, 2408:2488] = 224
    with guide.fixture('Centered cross RGB sensor scene'):
        rgb = pixels.tobytes()
        selection = camera.set_scene_rgb(4896, 3264, rgb)
        guide.report['center_scene'] = dict(sha256=sha256(rgb).hexdigest(), **selection)
    manual_focus(camera, guide)
    choose_size(camera, guide, 0)
    camera.return_to_shooting()
    camera.set_display_level('standard')


@card_files({'FUJIMOD/SETTINGS.JSN': b'{"teleconverter":{"upscale_jpeg":true}}'})
@walkthrough('Prepare a centered target with JPEG upscaling', role='test')
def target_upscaled_ready(camera, guide):
    target_ready(camera, guide)


def _capture_one(camera, guide, quality, quality_name, aspect, aspect_name,
                 zoom, zoom_name, teleconverted, panoramic, expected_dimensions=None, upscale=False):
    from tools.walkthroughs.framing.outcomes import apply_menu_choice
    camera.return_to_shooting()
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    camera.wait_until(lambda: camera.word('focal_length_loaded') == 1,
                      'teleconverter settings loaded', seconds=10)
    assert camera.word('FM_teleconverter_upscale') == upscale
    assert camera.word('FM_teleconverter_remember') == 0
    _choose(camera, guide, 0x3d, quality, quality_name)
    _choose(camera, guide, 0x6b, zoom, zoom_name)
    apply_menu_choice(camera, guide, 'shape_aspect_item', aspect, aspect_name)
    camera.return_to_shooting()
    with guide.step(f'Shoot {quality_name}, {aspect_name}, {zoom_name}'):
        photo = camera.take_photo()
        path = photo['path']
        jpeg = camera.card_file(path) if quality != 4 else None
        raf_path = path if quality == 4 else (path[:-4] + '.RAF' if quality == 2 else None)
        raf = camera.card_file(raf_path) if raf_path else None
        case_dir = camera.output / f'q{quality}_a{aspect}_z{zoom}'
        case_dir.mkdir(parents=True, exist_ok=True)
        case = dict(quality=quality_name, aspect=aspect_name, zoom=zoom_name,
                    photo=path, photo_info=photo, thumbnails={})
        if jpeg is not None:
            (case_dir / 'capture.jpg').write_bytes(jpeg)
            case['jpeg'] = _frame(jpeg)
            try:
                thumbnail, thumbnail_dimensions = _thumbnail(jpeg)
            except (AssertionError, struct.error) as error:
                case['thumbnails']['jpeg'] = dict(present=False, error=str(error))
            else:
                (case_dir / 'jpeg-exif-thumbnail.jpg').write_bytes(thumbnail)
                case['thumbnails']['jpeg'] = dict(_frame(thumbnail), present=True,
                                                  encoded_dimensions=thumbnail_dimensions)
        if raf is not None:
            (case_dir / 'capture.RAF').write_bytes(raf)
            assert raf.startswith(b'FUJIFILMCCD-RAW ')
            preview, preview_size, _, _, _, _ = struct.unpack_from('>6I', raf, 84)
            preview_bytes = raf[preview:preview + preview_size]
            (case_dir / 'raf-preview.jpg').write_bytes(preview_bytes)
            case['raf'] = dict(path=raf_path, bytes=len(raf),
                               sha256=sha256(raf).hexdigest(),
                               preview=_frame(preview_bytes))
            if aspect in (3, 8):
                selected_aspect = tuple(map(int, aspect_name.split(':')))
                case['raf']['capture_field'] = _frame(preview_bytes, selected_aspect)
                case['raf']['capture_field']['source'] = 'Centered native aspect within saved preview'
            try:
                thumbnail, thumbnail_dimensions = _thumbnail(preview_bytes)
            except (AssertionError, struct.error) as error:
                case['thumbnails']['raf_preview'] = dict(present=False, error=str(error))
            else:
                (case_dir / 'raf-preview-exif-thumbnail.jpg').write_bytes(thumbnail)
                case['thumbnails']['raf_preview'] = dict(
                    _frame(thumbnail), present=True, encoded_dimensions=thumbnail_dimensions)
        expected_aspect = (4896, 1808) if panoramic else (4896, 3264)
        expected_zoom = (3920, 1448) if panoramic else (3920, 2608)
        expected = expected_dimensions or (expected_zoom if teleconverted and not upscale else expected_aspect)
        expected_preview = RAW_PREVIEW_DIMENSIONS[aspect]
        case['expected_main_dimensions'] = expected
        case['expected_raf_preview_dimensions'] = expected_preview
        case['main_dimensions_match'] = (case.get('jpeg', {}).get('dimensions') == expected
            if jpeg is not None else case.get('raf', {}).get('preview', {}).get('dimensions') ==
            expected_preview)
        case['raf_preview_dimensions_match'] = (case.get('raf', {}).get('preview', {}).get('dimensions') ==
                                                expected_preview if raf is not None else None)
        guide.report['thumbnail_case'] = case
    with guide.step('Review the captured image'):
        shown = camera.enter_playback(photo)
        case['playback'] = shown
    with guide.step('Check native playback information'):
        playback_info = camera.show_photo_information()
        case['playback_info'] = playback_info
        expected_playback = expected_preview if quality == 4 else expected
        case['playback_dimensions_match'] = tuple(playback_info['dimensions']) == expected_playback
        assert case['playback_dimensions_match'], case
        assert case['main_dimensions_match'], json.dumps(case, sort_keys=True)
        if raf is not None:
            assert case['raf_preview_dimensions_match'], json.dumps(case, sort_keys=True)
        references = {}
        if jpeg is not None:
            references['jpeg'] = case['jpeg']
        if raf is not None:
            references['raf_preview'] = case['raf'].get('capture_field', case['raf']['preview'])
        for representation, rendered in references.items():
            thumbnail = case['thumbnails'].get(representation, {})
            assert thumbnail.get('present'), json.dumps(case, sort_keys=True)
            assert thumbnail['encoded_dimensions'] == (160, 120), case
            width, height = (int(value) for value in aspect_name.split(':'))
            aspect_error = abs(thumbnail['active_aspect'] / (width / height) - 1)
            assert aspect_error <= .025, json.dumps(case, sort_keys=True)
            assert max(abs(value) for value in thumbnail['active_center_error']) <= .015, case
            center_delta = tuple(abs(a - b) for a, b in zip(
                rendered['center_error'], thumbnail['center_error']))
            thumbnail['target_center_delta'] = center_delta
            assert max(center_delta) <= .035, json.dumps(case, sort_keys=True)
            differences = tuple(abs(a - b) for a, b in zip(
                rendered['active_target_fraction'], thumbnail['active_target_fraction']))
            thumbnail['target_fraction_delta'] = differences
            assert max(differences) <= .04, json.dumps(case, sort_keys=True)
        guide.report['thumbnail_case'] = case


def _capture_guide(quality, quality_name, aspect, aspect_name, zoom, zoom_name,
                   teleconverted, panoramic, expected_dimensions=None, upscale=False):
    title = f'Capture {quality_name}, {aspect_name}, {zoom_name} thumbnail framing'

    @walkthrough(title + (' with upscaling' if upscale else ''), role='test',
                 start_from=target_upscaled_ready if upscale else target_ready)
    def capture(camera, guide):
        _capture_one(camera, guide, quality, quality_name, aspect, aspect_name,
                     zoom, zoom_name, teleconverted, panoramic, expected_dimensions, upscale)

    capture.walkthrough_factory = True
    return capture


for quality, quality_name in QUALITIES:
    for aspect, aspect_name, zoom, zoom_name, teleconverted, panoramic in CASES:
        name = f'capture_q{quality}_a{aspect}_z{zoom}'
        globals()[name] = _capture_guide(quality, quality_name, aspect, aspect_name,
                                         zoom, zoom_name, teleconverted, panoramic)

for aspect, aspect_name, expected_dimensions in NATIVE_ASPECT_CASES:
    name = f'capture_native_{aspect_name.replace(":", "_")}'
    globals()[name] = _capture_guide(0, 'FINE', aspect, aspect_name, 0, 'OFF',
                                     False, False, expected_dimensions)

for quality, quality_name in QUALITIES:
    globals()[f'capture_q{quality}_a5_z2'] = _capture_guide(
        quality, quality_name, 5, '4:3', 2, '50mm', True, False, FOUR_THREE_50MM_SIZE)

for aspect, aspect_name, expected_dimensions in NATIVE_ASPECT_CASES:
    name = f'capture_q2_native_{aspect_name.replace(":", "_")}'
    globals()[name] = _capture_guide(2, 'FINE+RAW', aspect, aspect_name, 0, 'OFF',
                                     False, False, expected_dimensions)

globals()['capture_q2_native_1_1_35mm'] = _capture_guide(
    2, 'FINE+RAW', 8, '1:1', 1, '35mm', True, False, (2608, 2608))

for quality, quality_name in QUALITIES:
    for aspect, aspect_name, zoom, zoom_name, teleconverted, panoramic in CASES:
        name = f'capture_upscaled_q{quality}_a{aspect}_z{zoom}'
        globals()[name] = _capture_guide(quality, quality_name, aspect, aspect_name,
            zoom, zoom_name, teleconverted, panoramic, upscale=True)
