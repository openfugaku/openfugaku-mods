"""X-Processor 4 Focal menu (X-S10 3.11): SET UP > SAVE DATA SET-UP > RAW CROP FILE, and the files a cropped
FINE+RAW photograph leaves on the SD card with the setting ON.

The row is walked through the published-state navigation the X-Processor 4 bodies share
(`emulator.viewer.xt3_511.focal_nav`). The capture guide takes FINE+RAW photographs through the native shutter in
one session (SHOTS: 4:3 with the setting OFF and ON, the camera's own 16:9 and 1:1, and 3:2) and reads the SD card
after each. What it expects comes from the files stock wrote for the shot:

- the frame the sidecar's edges are normalized to is the RAF's own active size (RAF directory record 0x111);
- the crop is the saved JPEG's size, centered in that frame with the left edge on a multiple of 8, the encoder's
  own alignment.

The RAF is read when stock has finished it and again after the sidecar exists, and must be the same bytes: the
mod writes one new file and nothing else. Stock's own IMAGE SIZE bytes (INPUT ePixel, the size, and INPUT eAspect,
the camera's aspect) keep their values across the sidecar write.

A 3:2 photograph and one taken with RAW CROP FILE OFF must leave no sidecar: nothing is queued when stock names the
RAF, and after the last photograph the SD card is left alone for NO_SIDECAR_INSTRUCTIONS and must then list exactly
the expected sidecars. That wait comes once, at the end: about 8 s after the last key stock enters its idle power-save
step, which an emulator without the X-Processor 4 frame clock through sensor standby does not finish, and every later
key is then lost.
"""
import json
import struct
from hashlib import sha256
from io import BytesIO
from pathlib import PureWindowsPath

from PIL import Image

from fujimod._native.emulator import NativeError
from fujimod.walkthroughs import walkthrough
from emulator.viewer.xt3_511 import focal_nav as nav
from tools.emulator.prepare.card import InvalidFile
from tools.photo_files import raf_photo_metadata
from tools.walkthroughs.fixtures import still_capture_inputs

ROW = 'RAW CROP FILE'
GROUP = 'SAVE DATA SET-UP'
SET_UP = 'SET UP'
IMAGE_QUALITY = 'IMAGE QUALITY SETTING'
PACKET_BYTES = 544
# X-Processor 4's ASPECT RATIO list (fm_aspect_presets.h FM_ASPECT_XP4), by row.
PRESETS = {'16:9': 4, '3:2': 5, '4:3': 7, '1:1': 10}
# The camera's own aspect byte at each preset (INPUT eAspect: 1 3:2, 2 16:9, 3 1:1); an added ratio keeps 3:2.
NATIVE = {'16:9': 2, '3:2': 1, '4:3': 1, '1:1': 3}
# (ASPECT RATIO, RAW CROP FILE) of each photograph, in order.
SHOTS = (('4:3', 'OFF'), ('4:3', 'ON'), ('16:9', 'ON'), ('1:1', 'ON'), ('3:2', 'ON'))
# Instructions the SD card is left alone for after the last photograph (over 30 s of the camera's own clock, under
# AUTO POWER OFF): a sidecar follows its RAF by the 2 s media quiet, two 250 ms samples and the head read, then the
# same wait before the read of an existing sidecar and again before the write.
NO_SIDECAR_INSTRUCTIONS = 4_000_000_000
SAVE_LIMIT = 12_000_000_000
COUNTERS = ('raw_crop_queued', 'raw_crop_written', 'raw_crop_dropped', 'raw_crop_held', 'raw_crop_cancelled',
            'raw_crop_proceeds', 'raw_crop_not_raf', 'raw_crop_lost', 'raw_crop_abandoned', 'raw_crop_halted',
            'raw_crop_path_rejected', 'raw_crop_foreign', 'raw_crop_why', 'raw_crop_ticks')


def _tab(camera, title):
    titles = nav.tab_titles(camera)
    assert titles.count(title) == 1, titles
    if nav.state(camera).tab != titles.index(title):
        nav.rail_to(camera, titles.index(title))


@walkthrough('Choose RAW CROP FILE in the Focal menu', role='test')
def raw_crop_file_row(camera, guide):
    nav.open_page(camera)
    _tab(camera, SET_UP)
    nav.enter_group(camera, GROUP)
    choices = nav.walk_picker(camera, guide, ROW, lambda: nav.mod_int(camera, 'save_data_raw_crop_file'),
                              {'OFF': 0, 'ON': 1})
    assert choices == ['ON', 'OFF'], choices
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


def _native_aspect(camera):
    return camera.read(camera.mod_address('input_aspect'), 1)[0]


def _image_size(camera):
    """Stock's IMAGE SIZE bytes: (INPUT ePixel, INPUT eAspect)."""
    return camera.read(camera.mod_address('input_pixel'), 1)[0], _native_aspect(camera)


def _set(camera, guide, aspect, sidecar, state):
    """One visit of the page: stock's IMAGE SIZE bytes are the ones the last visit left, then ASPECT RATIO and,
    when it differs, RAW CROP FILE."""
    if state.get('image_size') is not None:
        assert _image_size(camera) == state['image_size'], ('IMAGE SIZE changed', _image_size(camera), state)
    nav.open_page(camera)
    _tab(camera, IMAGE_QUALITY)
    if state.get('quality') != 'FINE+RAW':
        with guide.step('Choose IMAGE QUALITY > FINE+RAW'):
            nav.choose_label(camera, 'IMAGE QUALITY', 'FINE+RAW')
            nav.wait_row_shows(camera, 'IMAGE QUALITY', 'FINE+RAW')
        state['quality'] = 'FINE+RAW'
    nav.open_picker(camera, 'ASPECT RATIO')
    nav.move_choice(camera, PRESETS[aspect])
    caption = nav.choice_label(camera)
    assert caption.split()[0] == aspect, (aspect, caption)
    with guide.step(f'Choose ASPECT RATIO > {caption}'):
        nav.apply_choice(camera, PRESETS[aspect])
    nav.wait_row_shows(camera, 'ASPECT RATIO', caption)
    width, height = map(int, aspect.split(':'))
    assert nav.mod_int(camera, 'shape_aspect_ratio') == width | height << 16
    camera.wait_until(lambda: _native_aspect(camera) == NATIVE[aspect], f'the camera aspect of {aspect}')
    if state.get('sidecar') != sidecar:
        _tab(camera, SET_UP)
        nav.enter_group(camera, GROUP)
        with guide.step(f'Choose {ROW} > {sidecar}'):
            nav.set_row(camera, ROW, sidecar)
        nav.leave_group(camera)
        state['sidecar'] = sidecar
    assert nav.mod_int(camera, 'save_data_raw_crop_file') == (sidecar == 'ON')
    nav.close_page(camera)
    # ASPECT RATIO is what sets the camera's aspect; RAW CROP FILE and the sidecar writes that follow leave it.
    state['image_size'] = _image_size(camera)


def _file(camera, path):
    """The file's bytes, or None while the SD card has no such complete file or is mid-transfer."""
    try:
        return camera.card_file(path)
    except (InvalidFile, NativeError):
        return None


def _listed(camera):
    """Every file path of the guest-written SD card, upper-case, or None while the board refuses it mid-transfer."""
    found = set()

    def walk(entries):
        for entry in entries:
            if entry['kind'] == 'directory':
                walk(entry.get('children') or ())
            else:
                found.add(entry['path'].upper())
    try:
        walk(json.loads(camera.board.card_medium(0).tree()))
    except NativeError:
        return None
    return found


def _saved(camera, stem):
    """The shot's JPEG and RAF once stock has finished both: a complete JPEG and a RAF whose sections end the
    file, with its active size."""
    jpeg, raf = _file(camera, stem + '.JPG'), _file(camera, stem + '.RAF')
    if not jpeg or not raf or not jpeg.endswith(b'\xff\xd9'):
        return None
    try:
        metadata = raf_photo_metadata(raf, stem + '.RAF')
        with Image.open(BytesIO(jpeg)) as image:
            image.load()
            size = image.size
    except (InvalidFile, OSError, SyntaxError, ValueError):
        return None
    return jpeg, raf, (metadata['width'], metadata['height']), size


def _raf_parts(raf):
    """The RAF's CFA section and its directory records by tag."""
    tags, tags_size, raw, raw_size = struct.unpack_from('>4I', raf, 92)
    count, = struct.unpack_from('>I', raf, tags)
    cursor, records = tags + 4, {}
    for _ in range(count):
        tag, length = struct.unpack_from('>2H', raf, cursor)
        records[tag] = raf[cursor + 4:cursor + 4 + length]
        cursor += 4 + length
    assert cursor == tags + tags_size, (cursor, tags, tags_size)
    return raf[raw:raw + raw_size], records


def _fraction(numerator, denominator):
    digits = (2 * numerator * 10**6 + denominator) // (2 * denominator)
    return f'{digits // 10**6}.{digits % 10**6:06d}'


def _edges(frame, size):
    """The centered window of a JPEG of `size` in the RAF's `frame`, as the sidecar's four attributes."""
    left, top = ((frame[0] - size[0]) // 2) & ~7, (frame[1] - size[1]) // 2
    return dict(CropTop=_fraction(top, frame[1]), CropLeft=_fraction(left, frame[0]),
                CropBottom=_fraction(top + size[1], frame[1]), CropRight=_fraction(left + size[0], frame[0]))


def _run(camera, instructions, description):
    end = camera.board.instructions + instructions
    camera.wait_until(lambda: camera.board.instructions >= end, description, instruction_limit=2 * instructions)


def _shoot(camera, guide, aspect, sidecar):
    counters = {name: camera.word(name) for name in ('raw_crop_queued', 'raw_crop_written', 'raw_crop_dropped')}
    image_size = _image_size(camera)
    native = image_size[1]
    with guide.step(f'Take a FINE+RAW photograph at {aspect} with {ROW} {sidecar}'):
        photo = camera.take_photo()
    stem = photo['path'][:-4]
    jpeg, raf, frame, size = camera.wait_until(lambda: _saved(camera, stem), f'{stem} JPEG and RAF complete',
                                               instruction_limit=SAVE_LIMIT)
    # The frame the mod normalizes to is a target fact; the RAF stock wrote says whether it is the right one.
    assert frame == tuple(int(camera.target['defines'][f'XPP_STILL_MAX_{side}'], 16) for side in ('WIDTH', 'HEIGHT')), frame
    cropped = size != frame and frame[0] * size[1] != frame[1] * size[0]
    assert cropped == (aspect != '3:2'), (aspect, frame, size)
    expected = sidecar == 'ON' and cropped
    xmp = stem + '.XMP'
    name = PureWindowsPath(stem).name
    label = f'{aspect.replace(":", "x")}-{sidecar.lower()}'
    for extension, payload in (('JPG', jpeg), ('RAF', raf)):
        (camera.output / f'{label}-{name}.{extension}').write_bytes(payload)
    cfa, records = _raf_parts(raf)
    row = dict(aspect=aspect, raw_crop_file=sidecar, path=stem, frame=frame, jpeg=size, raf_bytes=len(raf),
               raf_sha256=sha256(raf).hexdigest(), jpeg_sha256=sha256(jpeg).hexdigest(), image_size=image_size,
               cfa_sha256=sha256(cfa).hexdigest(),
               records={f'{tag:#06x}': value.hex() if len(value) <= 36 else sha256(value).hexdigest()
                        for tag, value in records.items()})
    if expected:
        with guide.step(f'{name}.XMP is written beside the RAF'):
            try:
                camera.wait_until(lambda: camera.word('raw_crop_written') > counters['raw_crop_written'],
                                  f'{xmp} written', instruction_limit=SAVE_LIMIT)
            except TimeoutError:
                raise AssertionError(f'no sidecar for {stem}: '
                                     f'{ {name: camera.word(name) for name in COUNTERS} }') from None
        packet = _file(camera, xmp)
        assert packet is not None, xmp
        (camera.output / f'{label}-{name}.XMP').write_bytes(packet)
        assert len(packet) == PACKET_BYTES and packet.startswith(b'<?xpacket begin='), (len(packet), packet[:32])
        text = packet.decode()
        edges = _edges(frame, size)
        for attribute, value in edges.items():
            assert f'crs:{attribute}="{value}"' in text, (attribute, value, text)
        assert 'crs:HasCrop="True"' in text and 'crs:AlreadyApplied="False"' in text, text
        assert camera.word('raw_crop_queued') == counters['raw_crop_queued'] + 1
        row.update(xmp_bytes=len(packet), xmp_sha256=sha256(packet).hexdigest(), edges=edges)
    else:
        # The hook ran when stock named the RAF, before writing it; `_no_other_sidecar` checks the SD card itself.
        assert camera.word('raw_crop_queued') == counters['raw_crop_queued'], 'nothing is queued'
        assert camera.word('raw_crop_written') == counters['raw_crop_written']
    assert camera.word('raw_crop_dropped') == counters['raw_crop_dropped']
    assert camera.word('raw_crop_head') == camera.word('raw_crop_tail')
    assert not camera.word('raw_crop_halted') and not camera.word('raw_crop_path_rejected')
    # The photograph is as stock left it, and so is the camera's own aspect.
    assert _file(camera, stem + '.RAF') == raf and _file(camera, stem + '.JPG') == jpeg, 'the photograph changed'
    assert _image_size(camera) == image_size and native == NATIVE[aspect], (image_size, _image_size(camera))
    row['counters'] = {name: camera.word(name) for name in COUNTERS}
    guide.report.setdefault('raw_crop_sidecars', []).append(row)
    print('RAW CROP FILE photograph', json.dumps(row), flush=True)
    return row


def _no_other_sidecar(camera, guide, rows):
    """After the time a sidecar takes: the SD card lists every photograph's two files, a sidecar beside exactly the
    cropped ON photographs, and the RAF and JPEG bytes stock left."""
    written, queued = camera.word('raw_crop_written'), camera.word('raw_crop_queued')
    with guide.step('No other sidecar is written'):
        _run(camera, NO_SIDECAR_INSTRUCTIONS, 'the time a sidecar would take')
        listed = camera.wait_until(lambda: _listed(camera), 'the SD card listing', instruction_limit=SAVE_LIMIT)
    stems = {row['path'][2:].upper(): row for row in rows}
    assert len(stems) == len(rows), sorted(stems)
    for extension in ('.RAF', '.JPG'):
        assert {path[:-4] for path in listed if path.endswith(extension)} == set(stems), sorted(listed)
    assert {path[:-4] for path in listed if path.endswith('.XMP')} == {
        stem for stem, row in stems.items() if 'edges' in row}, sorted(listed)
    assert (camera.word('raw_crop_written'), camera.word('raw_crop_queued')) == (written, queued)
    for row in rows:
        for extension, key in (('.RAF', 'raf_sha256'), ('.JPG', 'jpeg_sha256')):
            assert sha256(_file(camera, row['path'] + extension) or b'').hexdigest() == row[key], (row['path'], extension)


@still_capture_inputs
@walkthrough('Save an XMP sidecar beside each cropped RAF', role='test', feature='raw_crop_file')
def sidecars(camera, guide):
    camera.prepare_still_capture()
    camera.start_scene()
    camera.set_focus_mode('mf')
    state = dict(sidecar='ON' if nav.mod_int(camera, 'save_data_raw_crop_file') else 'OFF')
    assert state['sidecar'] == 'ON', 'RAW CROP FILE is ON by default'
    rows = []
    for aspect, sidecar in SHOTS:
        _set(camera, guide, aspect, sidecar, state)
        rows.append(_shoot(camera, guide, aspect, sidecar))
    _no_other_sidecar(camera, guide, rows)
    written = [row for row in rows if 'edges' in row]
    assert [(row['aspect'], row['raw_crop_file']) for row in written] == [
        shot for shot in SHOTS if shot[0] != '3:2' and shot[1] == 'ON'], written
    by = {(row['aspect'], row['raw_crop_file']): row for row in rows}
    for aspect in sorted({aspect for aspect, _ in SHOTS if {(aspect, 'ON'), (aspect, 'OFF')} <= set(SHOTS)}):
        on, off = by[aspect, 'ON'], by[aspect, 'OFF']
        assert on['jpeg'] == off['jpeg'], aspect
        # The RAF of an ON shot is the RAF of the OFF shot: the same CFA section and the same directory records.
        # Record 0xc000 is left out: stock changes bytes of it between two photographs of one scene.
        assert on['cfa_sha256'] == off['cfa_sha256'], aspect
        assert {tag: value for tag, value in on['records'].items() if tag != '0xc000'} == {
            tag: value for tag, value in off['records'].items() if tag != '0xc000'}, (aspect, on, off)
    assert camera.focal_health().error == 0
