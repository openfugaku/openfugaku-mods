"""RAW HIGHLIGHT through native selection, capture and photo information."""
import struct
from io import BytesIO
from fractions import Fraction
from tools.raw_exposure.raf_pixels import uncompressed_layout, pixel_summary

from PIL import Image
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.input_settings import input_setting
from tools.walkthroughs.fixtures import still_capture_inputs


def _same_capture_raf(camera, guide, photo, jpeg_tags):
    """Read the actual paired RAF once; playback inventory hides this pair."""
    from hashlib import sha256
    from pathlib import Path
    from tools import firmware_registry
    from tools.photo_files import raf_photo_metadata

    assert photo['path'].endswith('.JPG'), photo
    path = photo['path'][:-4] + '.RAF'
    payload = camera.card_file(path)
    digest = sha256(payload).hexdigest()
    relative = Path('photos') / Path(path).name
    destination = guide.output / relative
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_bytes(payload)
    artifact = dict(path=relative.as_posix(), native_path=path, bytes=len(payload), sha256=digest)
    # Retain a malformed artifact on failure, without reading it from SD again.
    guide.report.setdefault('raf_files', []).append(artifact)
    assert payload.startswith(b'FUJIFILMCCD-RAW '), path
    model = payload[28:60].split(b'\0', 1)[0].decode('ascii')
    assert model == firmware_registry.load(camera.catalog.firmware_id)['model']
    metadata = raf_photo_metadata(payload, path)
    assert (metadata['width'], metadata['height']) == tuple(photo['dimensions'])
    assert metadata['jpeg_width'] * photo['height'] == metadata['jpeg_height'] * photo['width']
    assert 0 < metadata['jpeg_width'] <= photo['width']
    assert 0 < metadata['jpeg_height'] <= photo['height']
    preview, preview_size, tags, tags_size, raw, raw_size = struct.unpack_from('>6I', payload, 84)
    count, = struct.unpack_from('>I', payload, tags)
    cursor, fields, order = tags + 4, {}, []
    for _ in range(count):
        assert cursor + 4 <= tags + tags_size
        tag, length = struct.unpack_from('>HH', payload, cursor)
        cursor += 4
        assert tag not in fields and cursor + length <= tags + tags_size
        fields[tag] = memoryview(payload)[cursor:cursor + length]
        order.append(tag)
        cursor += length
    assert cursor == tags + tags_size and order == sorted(order)
    assert fields[0x110] == struct.pack('>2H', 16, 24)
    assert fields[0x111] == struct.pack('>2H', photo['height'], photo['width'])
    raw_height, raw_width = struct.unpack('>2H', fields[0x100])
    assert (raw_width, raw_height) == (4992, 3296)
    assert raw_size == 2048 + raw_width * raw_height * 2
    data = fields[0xc000]
    assert len(data) == 21984
    target = camera.catalog.firmware_id
    # Selected-model native3:2 identities from aspect-ratio/raf.c, not its
    # panoramic guide's65:24 crop assertions.
    v3 = {'xe2-411': 0x03560000, 'xe2s-111': 0x03550000}
    if target in v3:
        assert struct.unpack_from('<I', data) == (v3[target],)
        assert struct.unpack_from('<I', data, 4) == (0x53545257,)
        sensor, pairs, code, jpeg = 8, 0x14, 0xe0, 0x1714
        assert struct.unpack_from('<I', data, code) == (1,)
    else:
        assert target == 'x70-110', ('Unqualified native RAF format', target)
        assert data[3] == 1
        sensor, pairs, code, jpeg = 4, 0x10, 0xd4, 0x16f8
        assert data[code] == 1
    assert struct.unpack_from('<3I', data, sensor) == (4936, 3296, 4944)
    for pair in range(7):
        assert struct.unpack_from('<2I', data, pairs + pair * 8) == (photo['width'], photo['height'])
    assert struct.unpack_from('<2I', data, jpeg) == tuple(photo['dimensions'])[::-1]
    layout = uncompressed_layout(payload[:148], payload[tags:tags + 256],
                                 payload[raw:raw + 2048], model=model)
    pixels = pixel_summary(payload, layout)
    guide.report.setdefault('raf_pixels', []).append(dict(artifact, layout=layout, **pixels))
    assert sum(row['above_black'] for row in pixels['colors']) > 1024, pixels
    assert max(row['maximum'] for row in pixels['colors']) > min(row['minimum'] for row in pixels['colors']), pixels

    def capture_identity(values):
        result = dict(iso=values[34855], metering=values[37383])
        for name, tag in (('shutter', 33434), ('aperture', 33437), ('compensation', 37380)):
            value = values[tag]
            pair = (value.numerator, value.denominator)
            if pair[1]:
                fraction = Fraction(*pair)
                pair = (fraction.numerator, fraction.denominator)
            result[name] = pair
        return result

    expected = capture_identity(jpeg_tags)
    with Image.open(BytesIO(payload[preview:preview + preview_size])) as image:
        paired = capture_identity(image.getexif().get_ifd(34665))
    guide.report.setdefault('raf_capture_exposure', []).append(dict(artifact,
        jpeg=expected, raf_preview=paired,
        limits='Paired exposure metadata identity only; unknown aperture remains unknown'))
    assert paired == expected, (paired, expected)
    guide.report.setdefault('raf_captures', []).append(dict(artifact, model=model,
        active_dimensions=photo['dimensions'], raw_dimensions=(raw_width, raw_height),
        raw_offset=raw, raw_bytes=raw_size, preview_offset=preview, preview_bytes=preview_size,
        preview_dimensions=(metadata['jpeg_width'], metadata['jpeg_height']),
        tags_offset=tags, tags_bytes=tags_size, tag_count=count,
        raf_data_header=bytes(data[:4]).hex(), crop_pairs_offset=hex(pairs),
        aspect_code_offset=hex(code), jpeg_size_offset=hex(jpeg),
        limits='Actual same-capture native RAF envelope, checked geometry, declared RAW code domain and paired EXIF; no exposure response, RAW development or physical calibration claim'))


@still_capture_inputs
@walkthrough('Expose and save a RAW HIGHLIGHT photograph')
def raw_highlight(camera, guide):
    camera.prepare_still_capture()
    face = ref(menu=0x31, key=6)
    with guide.step(t'Choose {face.path()}'):
        camera.select_menu_item(face)
    camera.open_menu_item(face)
    select_value(camera, 1)
    camera.press('menu')
    camera.return_to_shooting()
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    quality = ref(menu='ui_shooting_menu_node', key=0x3d)
    camera.open_menu_item(quality)
    with guide.step('Choose FINE+RAW'):
        select_value(camera, 2)
    camera.press('menu')
    camera.return_to_shooting()
    photometry = ref(menu='ui_shooting_menu_node', key=0x14)
    camera.open_menu_item(photometry)
    with guide.step('Choose RAW HIGHLIGHT'):
        select_value(camera, 4)
    camera.press('menu')

    def verify(camera, guide):
        camera.return_to_shooting()
        with guide.step('RAW HIGHLIGHT shooting view'):
            assert input_setting(camera, 'ccd_raw') == 2
            assert camera.word(camera.symbols['ui_input_settings'] + 0x90) == 1
            def report():
                return struct.unpack('<3I3i8f', camera.board.read_memory(
                    camera.symbols['highlight_meter_observation'], 56, 0))
            def result_ready():
                state = report()
                return state[:3] == (1, 1, 1) and state[7:9] == (360., 33.)
            camera.wait_until(result_ready, 'RAW HIGHLIGHT exposure result')
            state = report()
            assert state[3] == max(-32768, min(32767, int(state[6])-360+33)), state
        photo = camera.take_photo()
        with Image.open(BytesIO(camera.card_file(photo['path']))) as image:
            assert image.size == (4896, 3264)
            jpeg_tags = image.getexif().get_ifd(34665)
            assert jpeg_tags[37383] == 254
        _same_capture_raf(camera, guide, photo, jpeg_tags)
        with guide.step('View the RAW HIGHLIGHT photograph'):
            shown = camera.enter_playback(photo)
            assert shown['path'] == photo['path']
        with guide.step('View RAW HIGHLIGHT photo information'):
            info = camera.show_photo_information()
            assert info['dimensions'] == (4896, 3264) and info['info_display']
    camera.verify_option('highlight_picker', 4, verify)
