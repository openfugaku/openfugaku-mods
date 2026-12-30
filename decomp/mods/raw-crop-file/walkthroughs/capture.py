"""RAW CROP FILE: zoom and aspect-only RAW shots leave XMP crop sidecars."""
from io import BytesIO
from pathlib import PureWindowsPath
import struct
from PIL import Image
from fujimod.walkthroughs import ref, walkthrough
from tools.emulator.prepare.card import InvalidFile
from tools.walkthroughs.applicability import needs_capability
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, select_choice
from tools.walkthroughs.target import selected
from tools.walkthroughs.teleconverter import offered

ITEM = 'raw_crop_file_item'
LABELS = ('ON', 'OFF')
QUALITY_KEY = 0x3d
FOCAL_LENGTH_KEY = 0x6b
QUALITIES = {2: 'FINE+RAW'}
ZOOMS = ('OFF', '35mm', '50mm')
# FOCAL LENGTH 70 mm (50 mm equivalent) in the 4896 x 3264 frame: the window is
# 2744 x 1828 at 1076, 718, so these are the edges Lightroom reads.
SIDECAR_EDGES = dict(CropTop='0.219975', CropLeft='0.219771',
                     CropBottom='0.780025', CropRight='0.780229')


def _choose(camera, guide, key, index, label):
    item = ref(menu='ui_shooting_menu_node', key=key)
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step(f'Choose {label}'):
        select_choice(camera, index)
    camera.press('menu')


def _choose_save_data(camera, guide, index):
    item = ref(menu=ITEM)
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step(f'Choose {LABELS[index]}'):
        select_choice(camera, index)
    # S1 accepts the staged native choice and returns to shooting.
    camera.half_press_shutter()
    camera.return_to_shooting()
    assert camera.word('save_data_raw_crop_file') == (index == 0)


def _sidecar(path):
    return path[:-4] + '.XMP'


def _present(camera, path):
    try:
        camera.card_file(path)
    except InvalidFile:
        return False
    return True


def _shoot(camera, guide, text):
    with guide.step(text):
        return camera.take_photo()


def _maker_crop(jpeg, raw, edges, zoom):
    with Image.open(BytesIO(jpeg)) as image:
        width, height = image.size
        note = image.getexif().get_ifd(0x8769)[0x927c]
    count, = struct.unpack_from('<H', note, 12)
    fields = {}
    for index in range(count):
        at = 14 + index * 12
        tag, kind, count = struct.unpack_from('<HHI', note, at)
        size = count * {1: 1, 3: 2, 4: 4}.get(kind, 1)
        where = struct.unpack_from('<I', note, at + 8)[0] if size > 4 else at + 8
        fields[tag] = note[where:where + size]
    if edges is None:
        assert {0x1051, 0x1052, 0x1053}.isdisjoint(fields)
        return
    assert 0x1051 in fields, ('CropFlag missing', raw, len(note), sorted(fields))
    assert fields[0x1051][0] == raw
    assert struct.unpack_from('<H', fields[0x104d])[0] == (8 if zoom else 0)
    left, top = struct.unpack('<2I', fields[0x1052])
    crop_width, crop_height = struct.unpack('<2I', fields[0x1053])
    for edge, actual, scale in (
        ('CropLeft', left, width), ('CropTop', top, height),
        ('CropRight', left + crop_width, width), ('CropBottom', top + crop_height, height),
    ):
        assert abs(actual - float(edges[edge]) * scale) <= 2.01, (raw, edge, actual, edges)


def _embedded_metadata(camera, photo, edges, aspect, zoom):
    path = photo['path']
    jpeg = camera.card_file(path)
    (camera.output / PureWindowsPath(path).name).write_bytes(jpeg)
    try:
        _maker_crop(jpeg, 0, edges, zoom)
    except (AssertionError, KeyError) as error:
        (camera.output / 'crop-metadata-failed.jpg').write_bytes(jpeg)
        raise AssertionError((str(error), camera.word('FM_capture_crop_exif_status'),
                              camera.word('FM_capture_crop_exif_aspect'))) from error
    raf = camera.card_file(path[:-4] + '.RAF')
    (camera.output / PureWindowsPath(path[:-4] + '.RAF').name).write_bytes(raf)
    preview, size, directory, extent = struct.unpack_from('>4I', raf, 84)
    _maker_crop(raf[preview:preview + size], 1, edges, zoom)
    count, = struct.unpack_from('>I', raf, directory)
    at = directory + 4
    fields = {}
    for _ in range(count):
        tag, length = struct.unpack_from('>2H', raf, at)
        fields[tag] = raf[at + 4:at + 4 + length]
        at += 4 + length
    assert at == directory + extent
    # EXR II keeps the stock ten-record directory, which in-camera RAW
    # CONVERSION requires. Without zoom, an added ratio wider than 3:2 is
    # recorded in RAFData as stock records 16:9 (code 2); others keep code 1.
    assert tuple(fields) == (0x100, 0x110, 0x111, 0x112, 0x113,
                             0x130, 0x131, 0x141, 0x9650, 0xc000)
    wide = aspect[0] * 2 > aspect[1] * 3 and aspect != (16, 9)
    code = 2 if wide and not zoom else 1
    if fields[0xc000][3] == 1:
        assert fields[0xc000][0xd4] == code, (fields[0xc000][0xd4], code)
    else:
        assert struct.unpack_from('<I', fields[0xc000], 0xe0) == (code,)


def _written(camera, guide, photo, previous, text, edges=SIDECAR_EDGES, aspect=(3, 2), zoom=True):
    xmp = _sidecar(photo['path'])
    with guide.step(text):
        camera.wait_until(lambda: camera.word('raw_crop_written') > previous,
                          f'{xmp} written', seconds=10)
        payload = camera.card_file(xmp)
        (camera.output / PureWindowsPath(xmp).name).write_bytes(payload)
    assert payload.startswith(b'<?xpacket begin='), payload[:32]
    assert len(payload) == 544, len(payload)
    text = payload.decode()
    for name, value in edges.items():
        assert f'crs:{name}="{value}"' in text, (name, text)
    assert 'crs:HasCrop="True"' in text
    with guide.step('The RAF and JPEG carry the same crop metadata'):
        _embedded_metadata(camera, photo, edges, aspect, zoom)
    guide.report.setdefault('raw_crop_sidecars', []).append(
        dict(path=xmp, bytes=len(payload), edges=edges))


@still_capture_inputs
@walkthrough('Save an XMP sidecar for a RAW teleconverter shot', role='test',
             feature='raw_crop_file')
@needs_capability('digital_teleconverter')
def sidecar(camera, guide):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    _choose(camera, guide, QUALITY_KEY, 2, QUALITIES[2])
    _choose(camera, guide, FOCAL_LENGTH_KEY, 2, ZOOMS[2])
    camera.return_to_shooting()
    # Start from OFF so enabling the default-ON setting observes an actual commit.
    _choose_save_data(camera, guide, 1)
    _choose_save_data(camera, guide, 0)

    def verify_on(camera, guide):
        camera.return_to_shooting()
        written = camera.word('raw_crop_written')
        photo = _shoot(camera, guide, 'Take a FINE+RAW photo at 50 mm')
        _written(camera, guide, photo, written,
                 'The camera writes the sidecar beside the RAF')
    camera.verify_option(ITEM, 0, verify_on)



def _aspect_only(camera, guide, index, label, edges):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    _choose(camera, guide, QUALITY_KEY, 2, QUALITIES[2])
    with selected(camera.catalog.firmware_id):
        reset_zoom = offered()
    if reset_zoom:
        _choose(camera, guide, FOCAL_LENGTH_KEY, 0, ZOOMS[0])
    camera.return_to_shooting()
    _choose_save_data(camera, guide, 1)
    _choose_save_data(camera, guide, 0)

    def verify(camera, guide):
        apply_menu_choice(camera, guide, 'shape_aspect_item', index, label)
        camera.return_to_shooting()
        written = camera.word('raw_crop_written')
        photo = _shoot(camera, guide, f'Take a {label} FINE+RAW photo without zoom')
        _written(camera, guide, photo, written, 'The aspect-only sidecar carries the crop',
                 edges, tuple(map(int, label.split(':'))), False)
    camera.verify_option(ITEM, 0, verify)


@still_capture_inputs
@walkthrough('Save a 65:24 aspect-only RAW crop for Lightroom', role='test', feature='raw_crop_file')
def aspect_65_24(camera, guide):
    _aspect_only(camera, guide, 1, '65:24', dict(
        CropTop='0.223039', CropLeft='0.000000',
        CropBottom='0.776961', CropRight='1.000000'))


@still_capture_inputs
@walkthrough('Save a 4:3 aspect-only RAW crop for Lightroom', role='test', feature='raw_crop_file')
def aspect_4_3(camera, guide):
    _aspect_only(camera, guide, 5, '4:3', dict(
        CropTop='0.000000', CropLeft='0.055556',
        CropBottom='1.000000', CropRight='0.944444'))


@still_capture_inputs
@walkthrough('Save the composed aspect and teleconverter crop for Lightroom',
             role='test', feature='raw_crop_file')
@needs_capability('digital_teleconverter')
def combined(camera, guide):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    _choose(camera, guide, QUALITY_KEY, 2, QUALITIES[2])
    _choose(camera, guide, FOCAL_LENGTH_KEY, 1, ZOOMS[1])
    apply_menu_choice(camera, guide, 'shape_aspect_item', 1, '65:24')
    camera.return_to_shooting()
    _choose_save_data(camera, guide, 1)
    _choose_save_data(camera, guide, 0)

    def verify(camera, guide):
        camera.return_to_shooting()
        written = camera.word('raw_crop_written')
        photo = _shoot(camera, guide, 'Take a 65:24 FINE+RAW photo at 35 mm')
        # Shared geometry: (488, 908)-(4408, 2356) in the full active RAW.
        edges = dict(CropTop='0.278186', CropLeft='0.099673',
                     CropBottom='0.721814', CropRight='0.900327')
        _written(camera, guide, photo, written, 'The sidecar carries the composed crop',
                 edges, (65, 24), True)
    camera.verify_option(ITEM, 0, verify)


@still_capture_inputs
@walkthrough('Record crop metadata in a JPEG-only teleconverter photo', role='test', feature='raw_crop_file')
@needs_capability('digital_teleconverter')
def jpeg_only(camera, guide):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    _choose(camera, guide, QUALITY_KEY, 0, 'FINE')
    _choose(camera, guide, FOCAL_LENGTH_KEY, 2, ZOOMS[2])
    apply_menu_choice(camera, guide, 'shape_aspect_item', 1, '65:24')
    camera.return_to_shooting()
    queued = camera.word('raw_crop_queued')
    photo = _shoot(camera, guide, 'Take a 65:24 JPEG-only photo at 50 mm')
    # 2744 x 1014 retained pixels at (1076, 1124) in the active image.
    edges = dict(CropTop=1124 / 3264, CropLeft=1076 / 4896,
                 CropBottom=2138 / 3264, CropRight=3820 / 4896)
    with guide.step('The JPEG records the combined crop without a RAW sidecar'):
        _maker_crop(camera.card_file(photo['path']), 0, edges, True)
        assert camera.word('raw_crop_queued') == queued
        assert not _present(camera, _sidecar(photo['path']))


@still_capture_inputs
@walkthrough('Keep embedded crop metadata with XMP writing off', role='test', feature='raw_crop_file')
@needs_capability('digital_teleconverter')
def toggle(camera, guide):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    _choose(camera, guide, QUALITY_KEY, 2, QUALITIES[2])
    _choose(camera, guide, FOCAL_LENGTH_KEY, 2, ZOOMS[2])
    camera.return_to_shooting()
    _choose_save_data(camera, guide, 0)
    _choose_save_data(camera, guide, 1)

    def verify_off(camera, guide):
        camera.return_to_shooting()
        before = camera.word('raw_crop_queued')
        photo = _shoot(camera, guide, 'Take a FINE+RAW photo at 50 mm with RAW CROP FILE off')
        with guide.step('No crop is queued with RAW CROP FILE off'):
            assert camera.word('raw_crop_queued') == before
            _embedded_metadata(camera, photo, SIDECAR_EDGES, (3, 2), True)
        guide.report['raw_crop_off_photo'] = photo['path']
    camera.verify_option(ITEM, 1, verify_off)

    _choose_save_data(camera, guide, 0)
    written = camera.word('raw_crop_written')
    camera.return_to_shooting()
    photo = _shoot(camera, guide, 'Turn RAW CROP FILE on and shoot at 50 mm')
    _written(camera, guide, photo, written, 'The sidecar returns')
    with guide.step('The shot taken while RAW CROP FILE was off has no sidecar'):
        assert not _present(camera, _sidecar(guide.report['raw_crop_off_photo']))


@still_capture_inputs
@walkthrough('Leave an uncropped RAW photo without crop hints', role='test', feature='raw_crop_file')
def uncropped(camera, guide):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    _choose(camera, guide, QUALITY_KEY, 2, QUALITIES[2])
    with selected(camera.catalog.firmware_id):
        reset_zoom = offered()
    if reset_zoom:  # a body without the digital teleconverter has no zoom to reset
        _choose(camera, guide, FOCAL_LENGTH_KEY, 0, ZOOMS[0])
    camera.return_to_shooting()
    assert camera.word('save_data_raw_crop_file') == 1
    queued = camera.word('raw_crop_queued')
    photo = _shoot(camera, guide, 'Take an uncropped 3:2 FINE+RAW photo')
    with guide.step('No crop metadata or XMP file is added'):
        assert camera.word('raw_crop_queued') == queued
        assert not _present(camera, _sidecar(photo['path']))
        _embedded_metadata(camera, photo, None, (3, 2), False)
