"""Capture the panoramic RAW+JPEG combination through native controls."""
from hashlib import sha256
from io import BytesIO
from pathlib import Path
import struct

from PIL import Image
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import (
    apply_menu_choice, manual_focus, photograph, select_choice,
)
from tools.walkthroughs.framing.size import SIZES, choose_size
from tools.walkthroughs.photos import PhotoInventory
from tools.walkthroughs.input_settings import input_setting
from tools.walkthroughs.target import stock_setting_row

from ._playback import screen_on_failure


def _raf(camera, guide):
    photo = guide.report['photos'][-1]['files'][0]
    path = photo['path'][:-4] + '.RAF'
    payload = camera.card_file(path)
    payload_sha256 = sha256(payload).hexdigest()
    relative = Path('photos') / Path(path).name
    destination = guide.output / relative
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_bytes(payload)
    guide.report.setdefault('raf_files', []).append(dict(
        path=relative.as_posix(), native_path=path, bytes=len(payload), sha256=payload_sha256))
    assert payload.startswith(b'FUJIFILMCCD-RAW '), path
    preview, preview_size, tags, tags_size, raw, raw_size = struct.unpack_from('>6I', payload, 84)
    assert 108 <= preview < preview + preview_size <= tags < tags + tags_size <= raw
    assert raw + raw_size == len(payload), (raw, raw_size, len(payload))
    target = camera.inventory.manifest['target']
    # EXR II keeps the stock RAF preview and ten-record directory, which
    # in-camera RAW CONVERSION requires, and records the 65:24 crop inside
    # RAFData the way stock records 16:9: code 2 with the cropped frame pairs
    # and JPEG size.
    with Image.open(BytesIO(payload[preview:preview + preview_size])) as image:
        image.load()
        preview_dimensions = image.size
        expected_preview = (1920, 1280)
        assert preview_dimensions == expected_preview, preview_dimensions
        exif = image.getexif().get_ifd(0x8769)
        assert (exif[0xa002], exif[0xa003]) == expected_preview
    count, = struct.unpack_from('>I', payload, tags)
    cursor = tags + 4
    fields = {}
    for _ in range(count):
        tag, length = struct.unpack_from('>HH', payload, cursor)
        cursor += 4
        assert cursor + length <= tags + tags_size
        assert tag not in fields
        fields[tag] = payload[cursor:cursor + length]
        cursor += length
    assert cursor == tags + tags_size
    assert tuple(fields) == (0x100, 0x110, 0x111, 0x112, 0x113,
                             0x130, 0x131, 0x141, 0x9650, 0xc000)
    # The offsets come from the native producer/importer contracts.
    data = fields[0xc000]
    assert len(data) == 21984, len(data)
    v3_headers = {'xe2-411': bytes.fromhex('00005603'), 'xe2s-111': bytes.fromhex('00005503')}
    if target in v3_headers:
        assert data[:4] == v3_headers[target], (target, data[:4].hex())
        assert data[4:8] == bytes.fromhex('57525453'), data[4:8].hex()
        sensor, pairs, code, jpeg = 8, 0x14, 0xe0, 0x1714
        assert struct.unpack_from('<I', data, code) == (2,), data[code:code + 4].hex()
    else:
        # Preserve the existing V1 contract for bodies using this guide.
        # The X100T 1.11 (header 00005301) keeps the JPEG size at 0x1388.
        sensor, pairs, code = 4, 0x10, 0xd4
        jpeg = 0x1388 if data[:4] == bytes.fromhex('00005301') else 0x16f8
        assert data[3] == 1 and data[code] == 2, (data[3], data[code])
    assert struct.unpack_from('<3I', data, sensor) == (4936, 3296, 4944)
    full, crop = (4896, 3264), (4896, 1808)
    assert struct.unpack_from('<14I', data, pairs) == full + crop * 2 + full + crop * 3
    # The saved 65:24 JPEG at the selected size.
    width = photo['dimensions'][0]
    assert struct.unpack_from('<2I', data, jpeg) == (photo['dimensions'][1], width), photo
    assert fields[0x110] == struct.pack('>2H', 16, 24)
    assert fields[0x111] == struct.pack('>2H', 3264, 4896)
    height, width = struct.unpack('>2H', fields[0x100])
    assert (width, height) == (4992, 3296)
    assert raw_size == 2048 + width * height * 2
    guide.report.setdefault('raf_captures', []).append(dict(
        path=path, bytes=len(payload), sha256=payload_sha256,
        preview_dimensions=preview_dimensions, raw_dimensions=(width, height),
        raf_data_header=data[:4].hex(), crop_pairs_offset=hex(pairs),
        aspect_code_offset=hex(code), jpeg_size_offset=hex(jpeg)))


def _capture(camera, guide, size, *, autofocus=False, aspect_first=False):
    camera.prepare_still_capture()
    if autofocus:
        with guide.step('Set the focus switch to AF-S'):
            camera.set_focus_mode('afs')
            assert input_setting(camera, 'focus_mode') in range(1, 5)
    else:
        manual_focus(camera, guide)
    if aspect_first:
        apply_menu_choice(camera, guide, 'shape_aspect_item', 1, '65:24')
    quality = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_QUALITY',
                                firmware=camera.catalog.firmware_id)  # X70 0x3d, X100T 0x41
    with guide.step(t'Choose {quality.path()}'):
        camera.select_menu_item(quality)
    camera.open_menu_item(quality)
    with guide.step('Choose FINE+RAW'):
        select_choice(camera, 2)
    camera.press('menu')
    choose_size(camera, guide, size)
    if not aspect_first:
        apply_menu_choice(camera, guide, 'shape_aspect_item', 1, '65:24')
    camera.return_to_shooting()
    camera.set_display_level('standard')
    with guide.step('Shoot with FINE+RAW at 65:24'):
        assert input_setting(camera, 'quality') == 1
        assert input_setting(camera, 'ccd_raw') == 2
    def verify(camera, guide):
        photograph(camera, guide, 1)
        _raf(camera, guide)
    camera.verify_option('shape_aspect_item', 1, verify)


def _guide(size):
    @still_capture_inputs
    @walkthrough(f'Save an {SIZES[size]} 65:24 FINE+RAW photo')
    def selected(camera, guide):
        _capture(camera, guide, size)
        # The emulator adapter's stock RAW CONVERSION workflow, where it has one.
        if size == 0 and hasattr(camera, 'develop_raw_photo'):
            path = guide.report['raf_files'][-1]['native_path']
            with guide.step('Develop the RAF and store a JPEG'), screen_on_failure(camera, 'develop'):
                developed = camera.develop_raw_photo({'path': path})
                assert (developed.get('width'), developed.get('height')) == (4896, 1808), developed
    selected.walkthrough_factory = True
    return selected


fine_raw_l = _guide(0)
fine_raw_m = _guide(1)
fine_raw_s = _guide(2)


@still_capture_inputs
@walkthrough('Save a 65:24 FINE+RAW photo with AF-S')
def fine_raw_afs(camera, guide):
    _capture(camera, guide, 0, autofocus=True)


@still_capture_inputs
@walkthrough('Enable FINE+RAW after choosing 65:24 and save the first photo')
def fine_raw_repeat_ready(camera, guide):
    _capture(camera, guide, 0, aspect_first=True)


@still_capture_inputs
@walkthrough('Shoot a second 65:24 FINE+RAW photo', start_from=fine_raw_repeat_ready)
def fine_raw_repeat(camera, guide):
    inventory = PhotoInventory(camera.board)
    previous = {}
    def first_photo():
        nonlocal previous
        previous = inventory.poll()
        return bool(previous)
    camera.wait_until(first_photo, 'first RAW+JPEG photo on drained SD media', seconds=15)
    assert len(previous) == 1, previous
    guide.report['previous_photo'] = next(iter(previous.values()))
    photograph(camera, guide, 1)
    _raf(camera, guide)
    assert guide.report['photos'][-1]['files'][0]['path'] not in previous


@still_capture_inputs
@walkthrough('Save a detailed 65:24 FINE+RAW scene')
def fine_raw_detail(camera, guide):
    import numpy as np
    # Coherent scene structure survives live-view binning; full-resolution
    # seeded texture still exercises a detailed RAW+JPEG capture.
    pixels = np.random.default_rng(46).integers(24, 160, (3264, 4896, 3), dtype=np.uint8)
    rows = np.arange(3264)[:, None] // 384
    columns = np.arange(4896)[None, :] // 384
    pixels += (((rows + columns) & 1) * 64).astype(np.uint8)[:, :, None]
    pixels = pixels.tobytes()
    with guide.fixture('Seeded high-detail RGB sensor input'):
        selection = camera.set_scene_rgb(4896, 3264, pixels)
        guide.report['detail_scene'] = dict(seed=46, noise_range=(24, 160),
            coarse_block_pixels=384, coarse_delta=64, sha256=sha256(pixels).hexdigest(), **selection)
    _capture(camera, guide, 0)
