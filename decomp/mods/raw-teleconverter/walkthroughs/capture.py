"""Native quality/teleconverter controls, real card files and playback."""
from hashlib import sha256
from io import BytesIO
import struct

import numpy as np
from PIL import Image
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus, select_choice
from tools.walkthroughs.framing.size import choose_size
from tools.walkthroughs.input_settings import input_setting

ZOOMS = ('OFF', '35mm', '50mm')
QUALITIES = {0: 'FINE', 2: 'FINE+RAW', 3: 'NORMAL+RAW', 4: 'RAW'}


def _image(payload):
    with Image.open(BytesIO(payload)) as image:
        image.load()
        pixels = np.asarray(image.convert('RGB'), dtype=np.float32).mean(axis=2)
    target = pixels > (float(np.percentile(pixels, 10)) + float(pixels.max())) / 2
    rows, columns = np.nonzero(target)
    assert len(rows) > pixels.size // 100, 'Missing center target'
    center = (float(columns.mean()), float(rows.mean()))
    expected = ((pixels.shape[1] - 1) / 2, (pixels.shape[0] - 1) / 2)
    error = tuple((a - b) / size for a, b, size in zip(center, expected, pixels.shape[::-1]))
    assert max(abs(value) for value in error) < .015, (center, expected, error)
    return dict(dimensions=pixels.shape[::-1], center=center, fractional_error=error,
                target_fraction=float(target.mean()), sha256=sha256(payload).hexdigest())


def _magnification(image, zoom, panoramic):
    crop = ((4896, 3264), (3920, 2612), (2744, 1828))[zoom]
    expected = 201600 / (crop[0] * crop[1])
    if panoramic:
        expected *= 3264 / 1808
    assert abs(image['target_fraction'] / expected - 1) < .15, image


@walkthrough('Prepare a centered teleconverter target', role='test')
def target_ready(camera, guide):
    pixels = np.full((3264, 4896, 3), 32, dtype=np.uint8)
    pixels[1592:1672, 1648:3248] = 224
    pixels[1132:2132, 2408:2488] = 224
    with guide.fixture('Centered cross RGB sensor scene'):
        rgb = pixels.tobytes()
        selected = camera.set_scene_rgb(4896, 3264, rgb)
        guide.report['center_scene'] = dict(sha256=sha256(rgb).hexdigest(), **selected)
    manual_focus(camera, guide)
    choose_size(camera, guide, 0)
    camera.return_to_shooting()
    camera.set_display_level('standard')


def _choose(camera, guide, key, index, label):
    item = ref(menu='ui_shooting_menu_node', key=key)
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step(f'Choose {label}'):
        select_choice(camera, index)
    camera.press('menu')


def _raf(payload, zoom, panoramic):
    assert payload.startswith(b'FUJIFILMCCD-RAW ')
    preview, preview_size, tags, tags_size, raw, raw_size = struct.unpack_from('>6I', payload, 84)
    assert raw + raw_size == len(payload)
    cursor = tags + 4
    count, = struct.unpack_from('>I', payload, tags)
    fields = {}
    for _ in range(count):
        tag, length = struct.unpack_from('>2H', payload, cursor)
        cursor += 4
        assert cursor + length <= tags + tags_size
        assert tag not in fields
        fields[tag] = payload[cursor:cursor + length]
        cursor += length
    assert cursor == tags + tags_size
    assert fields[0x100] == struct.pack('>2H', 3296, 4992)
    assert fields[0x110] == struct.pack('>2H', 16, 24)
    assert fields[0x111] == struct.pack('>2H', 3264, 4896)
    assert raw_size == 2048 + 4992 * 3296 * 2
    # The stock ten-record directory keeps the RAF convertible in camera;
    # the preview MakerNote and RAW CROP FILE's sidecar carry the zoom crop.
    assert tuple(fields) == (0x100, 0x110, 0x111, 0x112, 0x113,
                             0x130, 0x131, 0x141, 0x9650, 0xc000)
    import rawpy
    with rawpy.imread(BytesIO(payload)) as raw_image:
        assert raw_image.raw_image.shape == (3296, 4992), raw_image.raw_image.shape
    result = _image(payload[preview:preview + preview_size])
    # The embedded preview keeps stock's 3:2 geometry, which playback
    # requires before it offers RAW CONVERSION; its field is uncropped.
    assert result['dimensions'] == (1920, 1280)
    _magnification(result, zoom, False)
    return dict(preview=result, tags={hex(tag): value.hex() for tag, value in fields.items()
                if tag in (0x100, 0x110, 0x111)},
                raw_sha256=sha256(payload[raw:]).hexdigest(), raw_bytes=raw_size)


def _capture(camera, guide, zoom, quality, *, panoramic=False, zoom_first=False):
    if 'shape_aspect_item' in camera.symbols:
        apply_menu_choice(camera, guide, 'shape_aspect_item', 1 if panoramic else 4,
                          '65:24' if panoramic else '3:2')
    if zoom_first:
        _choose(camera, guide, 0x3d, 0, 'FINE')
        _choose(camera, guide, 0x6b, zoom, ZOOMS[zoom])
    _choose(camera, guide, 0x3d, quality, QUALITIES[quality])
    if not zoom_first:
        _choose(camera, guide, 0x6b, zoom, ZOOMS[zoom])
    camera.return_to_shooting()
    settings = camera.symbols['ui_input_settings']
    with guide.step(f'Shoot at {ZOOMS[zoom]} with {QUALITIES[quality]}'):
        assert camera.word(settings + 0x688) == zoom
        assert camera.word(settings + 0x67c) == int(zoom != 0)
        assert input_setting(camera, 'ccd_raw') == (1 if quality == 4 else 2 if quality in (2, 3) else 0)
    with guide.step('Press the shutter to take a photo'):
        photo = camera.take_photo()
    result = dict(zoom=ZOOMS[zoom], quality=QUALITIES[quality], panoramic=panoramic,
                  path=photo['path'], dimensions=photo['dimensions'])
    if quality == 4:
        payload = camera.card_file(photo['path'])
        preview, preview_size = struct.unpack_from('>2I', payload, 84)
        (camera.output / 'raf-preview.jpg').write_bytes(payload[preview:preview + preview_size])
        result['raf'] = _raf(payload, zoom, panoramic)
    else:
        payload = camera.card_file(photo['path'])
        (camera.output / 'capture.jpg').write_bytes(payload)
        result['jpeg'] = _image(payload)
        _magnification(result['jpeg'], zoom, panoramic)
        native = ('FM_teleconverter_upscale' in camera.symbols and
                  camera.word('FM_teleconverter_upscale') == 0)
        expected = ((2736, 1008) if panoramic else (2736, 1824)) if native and zoom == 2 else (
            ((3920, 1448) if panoramic else (3920, 2608)) if native and zoom == 1 else
            ((4896, 1808) if panoramic else (4896, 3264)))
        assert result['jpeg']['dimensions'] == expected, (result['jpeg']['dimensions'], expected)
        if quality in (2, 3):
            raw_payload = camera.card_file(photo['path'][:-4] + '.RAF')
            preview, preview_size = struct.unpack_from('>2I', raw_payload, 84)
            (camera.output / 'raf-preview.jpg').write_bytes(raw_payload[preview:preview + preview_size])
            result['raf'] = _raf(raw_payload, zoom, panoramic)
    guide.report.setdefault('teleconverter_captures', []).append(result)
    with guide.step('Press PLAY to view the photo'):
        shown = camera.enter_playback(photo)
        assert shown['path'] == photo['path']
    with guide.step('Press DISP/BACK to show photo information'):
        info = camera.show_photo_information()
        # Stock RAW playback decodes and reports the RAF's embedded preview.
        # _raf above independently verifies the full sensor/mosaic dimensions.
        expected_info = result['raf']['preview']['dimensions'] if quality == 4 else photo['dimensions']
        assert tuple(info['dimensions']) == tuple(expected_info), (info['dimensions'], expected_info)


def _guide(zoom, quality, panoramic=False, zoom_first=False):
    @walkthrough(f'Save {QUALITIES[quality]} at {ZOOMS[zoom]}' + (' in 65:24' if panoramic else ''),
                 start_from=target_ready)
    def selected(camera, guide):
        _capture(camera, guide, zoom, quality, panoramic=panoramic, zoom_first=zoom_first)
    selected.walkthrough_factory = True
    return selected


for _zoom, _name in enumerate(('off', '35mm', '50mm')):
    for _quality, _prefix in ((0, 'jpeg'), (2, 'raw_jpeg'), (4, 'raw')):
        globals()[f'{_prefix}_{_name}'] = _guide(_zoom, _quality)
raw_jpeg_50mm_panorama = _guide(2, 2, panoramic=True)
raw_jpeg_35mm_transition = _guide(1, 2, zoom_first=True)
normal_raw_50mm = _guide(2, 3)


@needs_built('film-grain')
@walkthrough('Shoot RAW+JPEG at 35mm and 50mm with the still-effect chain')
def raw_jpeg_chain(camera, guide):
    """RAW zoom metadata and the once-per-capture CC → grain → halation chain
    coexist at both teleconverter crops. Each pass runs on the RAF preview;
    JPEG encoding reuses that processed plane."""
    _choose(camera, guide, 0x3d, 2, 'FINE+RAW')
    _choose(camera, guide, 0x6b, 0, 'OFF')
    apply_menu_choice(camera, guide, 'color_chrome_effect_item', 2, 'STRONG')
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', 2, 'STRONG')
    apply_menu_choice(camera, guide, 'halation_strength_item', 3, 'STRONG')
    camera.return_to_shooting()
    camera.take_photo()  # settle exposure on the target scene
    counters = ('color_chrome_shots', 'film_grain_shots', 'halation_shots')
    expected_status = ('color_chrome_last_status', 'film_grain_last_skipped', 'halation_last_status')
    for zoom in (1, 2):
        _choose(camera, guide, 0x6b, zoom, ZOOMS[zoom])
        camera.return_to_shooting()
        settings = camera.symbols['ui_input_settings']
        with guide.step(f'Shoot FINE+RAW at {ZOOMS[zoom]} with all three effects'):
            assert camera.word(settings + 0x688) == zoom
            assert camera.word(settings + 0x67c) == 1
            assert input_setting(camera, 'ccd_raw') == 2
            before = [camera.word(camera.symbols[name]) for name in counters]
            photo = camera.take_photo()
            after = [camera.word(camera.symbols[name]) for name in counters]
            statuses = tuple(camera.word(camera.symbols[name]) for name in expected_status)
            assert [a - b for a, b in zip(after, before)] == [1, 1, 1], (before, after)
            assert statuses == (6, 3, 6), statuses
            raw_path = photo['path'][:-4] + '.RAF'
            raf = _raf(camera.card_file(raw_path), zoom, False)
            guide.report.setdefault('raw_teleconverter_chain', []).append(
                dict(zoom=ZOOMS[zoom], jpeg=photo['path'], raf=raw_path,
                     passes=[a - b for a, b in zip(after, before)], statuses=statuses,
                     raf_tags=raf['tags'], raw_bytes=raf['raw_bytes']))
