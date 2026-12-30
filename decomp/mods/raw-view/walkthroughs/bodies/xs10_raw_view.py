"""X-S10 3.11: RAW VIEW ASSIST switches the live view's colour registers, and nothing else.

lib/films/live-preview/xp4 sends stock's own live colour block 0 with lib/development/xp4/headroom-view's words laid over it while the view is
on. The guides read the image pipeline's registers from the emulated device and compare them with what the host
computes: stock's block 0 as it lies in memory, with the words of headroom-view/generate.py over it. The emulator does not
develop the live picture, so no guide says what the view looks like on the screen; `_response` puts a row of sensor
levels through the registers' white balance, tone gain and curve on the host instead.

- `menu_row`: SET UP > SCREEN SET-UP > RAW VIEW ASSIST, OFF and ON on the Focal page, each with its registers, and the
  status icon on the shooting screen.
- `rec_button`: the same switch on REC BUTTON (BUTTON/DIAL SETTING), twice, and no movie starts.
- `restart`: a cold start keeps the choice on REC BUTTON, and starts with the view off.
- `fn_button`: the action in FUNCTION (Fn) SETTING, given to the movie record button there, and one press for on and one
  for off. Not the Q button: Focalized UI opens its Q screen at every press of it, whatever function it has.
- `viewfinder`: with the eye at the sensor and stock's shooting information shown, the same button switches the icon in a
  place that stock leaves empty, and nothing else in that picture.
- `other_looks`: with an added film, and with a TONE CURVE value, OFF brings back that look's registers.
- `photos`: the JPEG and the RAW file of a photo taken with the view on are those taken with it off, byte for byte but for
  the time and the shot number, which also tell two photos with it off apart; a photo with another film differs.
- `movie`: off at the movie position of the mode dial and while a movie records, also one the record button starts at a
  still position; on again afterwards.
"""
from collections import defaultdict
from importlib import import_module
import importlib.util
from io import BytesIO
import json
from pathlib import Path
import re
import struct

import numpy as np
from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import movie_recording_inputs, still_capture_inputs

from decomp.mods.controls.walkthroughs.bodies.xs10_menu import REC, _open_group, choose as choose_control
from emulator.viewer.xs10_311 import focal_nav as nav
from emulator.viewer.xt3_511 import focal_fn_rows as fn

films = import_module('decomp.mods.film-sims.walkthroughs.focal-keypad.tone')
curve = import_module('decomp.mods.tone-curve.xs10.walkthroughs.focal')
fn_list = import_module('decomp.mods.focalized-ui.xs10.walkthroughs.fn_rows')
files = import_module('decomp.mods.raw-crop-file.walkthroughs.focal.sidecar')
finder = import_module('decomp.mods.focalized-ui.xs10.walkthroughs.viewfinder')

MODS = Path(__file__).resolve().parents[3]
ROW, SET_UP, SCREEN_SET_UP = 'RAW VIEW ASSIST', 'SET UP', 'SCREEN SET-UP'
ANCHOR = 'PREVIEW DEPTH OF FIELD'
OFF, ON = 0, 1
STILL, MOVIE = 'M', 'F'
BANK, BASE = 'xp4-register-bank', 0xfff68000
RUNS, RUN = 0x80, struct.Struct('<IIHH')               # live_colour_runs: register, block offset, words
BLOCK_BYTES = 0x41c
UNSENT = {0x100, 0x104, 0xd00}                         # words of the block that no stage writer sends
ICON = (4, 354, 40, 390)                                # lib/stock-display/xp4/status-icon, in layout pixels
FINDER_ICON = (19, 494, 55, 530)                         # the same in the viewfinder's 1024x768 picture
FN_REC = 1                                              # the movie record button's row key in FUNCTION (Fn) SETTING
FULL_SCALE = 16383
CLOCK = re.compile(rb'\d{4}:\d\d:\d\d \d\d:\d\d:\d\d')         # the time of capture in a photo's files
MAKER_NOTE, SHOT_TAG = b'FUJIFILM\x0c\0\0\0', 0x1438
SETTINGS_RECORD, SHOT_WORD = 0xc000, 0x2318             # in the RAF's header block


def _generator():
    spec = importlib.util.spec_from_file_location(
        'headroom_xp4_generate', MODS / 'lib/development/xp4/headroom-view/generate.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


VIEW = _generator().words()                            # {register offset: (value, mask)}


def _symbol(camera, name):
    try:
        return camera.stock_address(name)
    except KeyError:
        return camera.mod_address(name)


def _registers(camera):
    """{offset from the live base: value} of the pipeline's register device; it lists no register before its first
    write, and such a register reads 0."""
    for device in json.loads(camera.board.native.device_states(BANK)):
        registers = {int(address) - BASE: value for address, value in device['registers'].items()}
        if 4 in registers:
            return defaultdict(int, registers)
    raise AssertionError('the emulated board holds no live colour registers')


def _until(camera, ready, seconds=3):
    """As camera.wait_until, looking every 50 million instructions: the register device and the screen are slow to
    read."""
    end = camera.board.instructions + seconds * 1_000_000_000
    while not ready():
        if camera.board.instructions >= end:
            return False
        camera._run(50_000_000)
    return True


def _stock_words(camera):
    """{offset: value} of stock's live colour block 0 in memory, by the register stock's own table gives each word."""
    block = struct.unpack(f'<{BLOCK_BYTES // 4}I', camera.read(_symbol(camera, 'live_colour_blocks'), BLOCK_BYTES))
    table = camera.read(_symbol(camera, 'live_colour_runs'), RUNS * RUN.size)
    words = {}
    for register, offset, count, _ in RUN.iter_unpack(table):
        words.update({register - BASE + 4 * i: block[offset // 4 + i] for i in range(count)})
    return {register: value for register, value in words.items() if register not in UNSENT}


def _with_view(words):
    return {offset: value if offset not in VIEW else value & ~VIEW[offset][1] | VIEW[offset][0]
            for offset, value in words.items()}


def _differences(camera, view):
    stock = _stock_words(camera)
    wanted, registers = _with_view(stock) if view else stock, _registers(camera)
    return {hex(offset): (hex(registers[offset]), hex(value)) for offset, value in wanted.items()
            if registers[offset] != value}


def _check_registers(camera, view, what, seconds=3):
    """The registers hold stock's block with (`view`) or without the view's words. Returns them."""
    _until(camera, lambda: not _differences(camera, view), seconds)
    assert not (left := _differences(camera, view)), f'{what}: {len(left)} live registers differ: {left}'
    registers = _registers(camera)
    assert set(VIEW) <= set(_stock_words(camera)), 'the view has words that stock never sends'
    # The other state must not pass the same comparison.
    assert _differences(camera, not view), f'{what}: the registers do not tell the view from stock'
    return {offset: registers[offset] for offset in _stock_words(camera)}


def _response(registers, levels):
    """The curve's output for grey sensor levels (Q14, after stock's own scaling) through the registers' white balance
    (Q8), the first tone gain (Q9) and the green curve: ten cubic Bezier segments. Host arithmetic, not the picture."""
    gain = (registers[0x108] >> 16 & 0x7fff) / 256 * ((registers[0x200] & 0x3fff) / 512)
    widths = [16 << (registers[0x400 + 4 * (i // 8)] >> 4 * (i % 8) & 15) for i in range(10)]
    words = [registers[0x448 + 4 * i] for i in range(16)]
    points = [value for word in words for value in (word & 0x3fff, word >> 16 & 0x3fff)][:31]
    result = []
    for level in levels:
        x = min(level * gain / 2, sum(widths) - 1e-6)
        for segment, width in enumerate(widths):
            if x < width:
                break
            x -= width
        t, p = x / width, points[3 * segment:3 * segment + 4]
        result.append(round((1 - t) ** 3 * p[0] + 3 * (1 - t) ** 2 * t * p[1] + 3 * (1 - t) * t * t * p[2] + t ** 3 * p[3]))
    return result


def _enabled(camera):
    return nav.mod_int(camera, 'raw_view_enabled')


def _open_row(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, SCREEN_SET_UP)
    nav.goto_row(camera, ROW)


def _close(camera):
    while nav.state(camera).depth:
        nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


def _set(camera, guide, value):
    _open_row(camera)
    with guide.step(f'Choose {ROW} > {"ON" if value else "OFF"}'):
        nav.set_row(camera, ROW, 'ON' if value else 'OFF')
    assert _enabled(camera) == value
    _close(camera)


def _switch(camera, guide, value):
    """One press of the movie record button that REC BUTTON gave to RAW VIEW ASSIST."""
    with guide.step(f'Press the movie record button: {ROW} is {"on" if value else "off"}'):
        camera.press('movie_recording_button', until=False)
        camera.wait_until(lambda: _enabled(camera) == value, f'the button to switch {ROW}', seconds=3)


def _icon(camera):
    """The bright pixels of the icon's place on the shooting screen."""
    image = np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB')).astype(int)
    left, top, right, bottom = ICON
    return int((image[top:bottom, left:right].min(axis=2) > 180).sum())


def _check_icon(camera, guide, value, without):
    with guide.step(f'The shooting screen {"shows" if value else "no longer shows"} the {ROW} icon'):
        assert _until(camera, lambda: _icon(camera) > without + 100 if value else _icon(camera) == without), \
            (value, _icon(camera), without)


@walkthrough('Switch RAW VIEW ASSIST in the menu on the X-S10', role='test')
def menu_row(camera, guide):
    camera.set_mode_dial(STILL)
    before = _check_registers(camera, OFF, 'from power-on')
    without = _icon(camera)
    _open_row(camera)
    assert nav.focused(camera) == (ROW, 'OFF'), nav.focused(camera)
    choices = nav.walk_picker(camera, guide, ROW, lambda: _enabled(camera), {'OFF': OFF, 'ON': ON})
    assert choices == ['OFF', 'ON'], choices
    _close(camera)
    _set(camera, guide, ON)
    shown = _check_registers(camera, ON, 'ON')
    _check_icon(camera, guide, ON, without)
    levels = [FULL_SCALE * i // 16 for i in range(1, 17)]
    stock, view = _response(before, levels), _response(shown, levels)
    with guide.step('On the host, the view\'s curve still rises where stock\'s has ended'):
        guide.report['raw_view_response'] = dict(levels=levels, stock=stock, view=view)
        print('RAW VIEW response', json.dumps(guide.report['raw_view_response']))
        assert all(low < high for low, high in zip(view, view[1:])), view
        assert stock[-1] - stock[len(stock) // 2] < 64 < view[-1] - view[len(view) // 2], (stock, view)
    _set(camera, guide, OFF)
    after = _check_registers(camera, OFF, 'OFF again')
    assert after == before, {hex(o): (hex(before[o]), hex(after[o])) for o in before if before[o] != after[o]}
    _check_icon(camera, guide, OFF, without)


def _presses(camera, guide, press, what, values):
    """The button switches the view to each of `values`, each time with the registers and the icon."""
    before = _check_registers(camera, OFF, 'before the first press')
    without = _icon(camera)
    mode = camera.mode()
    for value in values:
        with guide.step(f'Press {what}: the view is {"on" if value else "off"}'):
            press()
            camera.wait_until(lambda: _enabled(camera) == value, f'{what} to switch the view', seconds=3)
        # At a fixed exposure stock seldom sends its live colours: without the producer's request this takes far longer.
        registers = _check_registers(camera, value, what, seconds=0.2)
        assert value or registers == before, 'OFF did not bring back the registers'
        _check_icon(camera, guide, value, without)
        assert camera.mode() == mode and not camera.menu_open(), (camera.mode(), camera.menu_open())


@walkthrough('Switch RAW VIEW ASSIST with a function button on the X-S10', role='test')
def fn_button(camera, guide):
    camera.set_mode_dial(STILL)
    fn_list._open(camera, 'BUTTON/DIAL SETTING', 'FUNCTION (Fn) SETTING')
    nav.goto_index(camera, fn.row_keys(camera, fn_list._fn(camera)).index(FN_REC))
    row, _ = nav.focused(camera)
    nav.open_picker(camera, row)
    choices = []
    for index in range(nav.state(camera).choices):          # not the whole list: it is long, and each step takes a key
        nav.move_choice(camera, index)
        choices.append(nav.choice_label(camera))
        if choices[-1] == ROW:
            break
    assert choices[-2:] == [ANCHOR, ROW], choices
    with guide.step(f'Choose {row} > {ROW}'):
        nav.apply_choice(camera, len(choices) - 1)
    nav.wait_row_shows(camera, row, ROW)
    _close(camera)
    _presses(camera, guide, lambda: camera.press('movie_recording_button', until=False), 'the movie record button', (ON, OFF))


def _record_button(camera, still, recording):
    """Stock's movie record button, until the record-mode byte left (`recording`) or came back to `still`."""
    camera.press('movie_recording_button', until=False)
    camera.wait_until(lambda: (camera.record_mode() != still) == recording,
                      f'the movie to {"start" if recording else "stop"}', seconds=10)


@movie_recording_inputs
@walkthrough('Switch RAW VIEW ASSIST with the movie record button on the X-S10', role='test')
def rec_button(camera, guide):
    # The board models no lens: without SHOOT WITHOUT LENS stock starts no movie, and "no movie started" says nothing.
    camera.set_mode_dial(STILL)
    camera._ensure_shoot_without_lens()
    choose_control(camera, guide, REC, ROW)
    still = camera.record_mode()
    _presses(camera, guide, lambda: camera.press('movie_recording_button', until=False), 'the movie record button',
             (ON, OFF, ON, OFF))
    assert camera.record_mode() == still, 'the button started a movie'
    choose_control(camera, guide, REC, 'DEFAULT')
    with guide.step('With REC BUTTON at DEFAULT the button starts a movie and leaves the view off'):
        _record_button(camera, still, recording=True)
        assert _enabled(camera) == OFF
    with guide.step('Stop the movie'):
        _record_button(camera, still, recording=False)


def _finder_pixels(picture):
    """height x width x (red, green, blue, opacity) of a picture of the viewfinder."""
    width, height = finder.SIZE[finder.VIEWFINDER]
    return np.frombuffer(picture, 'u1').reshape(height, width, 4)[..., ::-1]


def _finder_ink(picture):
    """(drawn pixels in the whole picture, those in the icon's place)"""
    drawn = _finder_pixels(picture)[..., 3] > 0
    left, top, right, bottom = FINDER_ICON
    return int(drawn.sum()), int(drawn[top:bottom, left:right].sum())


def _finder_information(camera, presents):
    """The viewfinder's picture with stock's shooting information: one of the displays that DISP/BACK steps through is empty."""
    since = camera.board.virtual_ticks
    picture = finder._look(camera, presents, True)
    for _ in range(4):
        if _finder_ink(picture)[0] > 10_000:
            return picture
        camera.press('back', until=False)
        finder.handoff.run(camera, finder.SETTLED)
        picture = presents.picture(finder.VIEWFINDER, since)
    raise AssertionError('no display of the viewfinder shows the shooting information')


def _save_finder(picture, path):
    """The picture over grey: the emulator has no live picture under it."""
    image = Image.fromarray(_finder_pixels(picture).copy(), 'RGBA')
    Image.alpha_composite(Image.new('RGBA', image.size, (90, 90, 90, 255)), image).convert('RGB').save(path)


def _finder_changes(before, after):
    """(changed pixels in the icon's place, changed pixels anywhere else) between two pictures of the viewfinder."""
    width, height = finder.SIZE[finder.VIEWFINDER]
    changed = np.frombuffer(before, '<u4').reshape(height, width) != np.frombuffer(after, '<u4').reshape(height, width)
    left, top, right, bottom = FINDER_ICON
    inside = int(changed[top:bottom, left:right].sum())
    return inside, int(changed.sum()) - inside


@walkthrough('RAW VIEW ASSIST shows its icon in the viewfinder on the X-S10', role='test')
def viewfinder(camera, guide):
    camera.set_mode_dial(STILL)
    choose_control(camera, guide, REC, ROW)
    presents = finder.Presents(camera)
    with guide.step('Look through the viewfinder and press DISP/BACK until it shows the shooting information'):
        off = _finder_information(camera, presents)
        assert _finder_ink(off)[1] == 0, "stock draws in the icon's place"
    pictures = {}
    for value in (ON, OFF):
        since = camera.board.virtual_ticks
        _switch(camera, guide, value)
        with guide.step(f'The viewfinder {"shows" if value else "no longer shows"} the {ROW} icon'):
            finder.handoff.run(camera, finder.SETTLED)
            pictures[value] = presents.picture(finder.VIEWFINDER, since)
            _save_finder(pictures[value], guide.output / f'viewfinder-{"on" if value else "off"}.png')
            inside, outside = _finder_changes(off, pictures[value])
            guide.report[f'viewfinder_icon_{"on" if value else "off"}'] = dict(changed=inside, elsewhere=outside)
            assert (inside > 600 if value else inside == 0) and outside == 0, (value, inside, outside)
    _check_registers(camera, OFF, 'OFF in the viewfinder')


@walkthrough('REC BUTTON keeps RAW VIEW ASSIST over a restart on the X-S10, and the view starts OFF', role='test')
def restart(camera, guide):
    choose_control(camera, guide, REC, ROW)
    _switch(camera, guide, ON)
    camera.wait_until(lambda: b'"raw_view"' in (files._file(camera, 'C:/FUJIMOD/SETTINGS.JSN') or b''),
                      'the choice saved on the SD card', seconds=10)
    with guide.step('Switch the camera off and on'):
        camera.restart_with_sd_card()
        camera.return_to_shooting()
    assert _enabled(camera) == OFF
    _check_registers(camera, OFF, 'after the restart')
    _switch(camera, guide, ON)
    _check_registers(camera, ON, 'on after the restart')
    with guide.step('The menu names the choice the first time it lists the row'):
        _open_group(camera)
        nav.goto_row(camera, 'REC BUTTON')
        assert nav.focused(camera) == ('REC BUTTON', ROW), nav.focused(camera)
    _close(camera)


def _tone_curve(camera, guide):
    """TONE CURVE's HIGHLIGHT one half step from where it is, kept with MENU/OK."""
    curve._to_tone_curve(camera, guide)
    opened = curve._open_editor(camera, guide)
    curve._select(camera, 0)
    key = 'up' if opened['highlight'] < curve.HIGHEST else 'down'
    with guide.step(f'Press {key.upper()} and keep it with MENU/OK'):
        camera.press(key, until=lambda: curve._editor(camera)['highlight'] != opened['highlight'], description='HIGHLIGHT')
        camera.press('menu_ok', until=lambda: curve._editor(camera)['open'] == 0, description='the editor to close')
    nav.close_page(camera)


@walkthrough('RAW VIEW ASSIST gives an added film and TONE CURVE their live colours back on the X-S10', role='test')
def other_looks(camera, guide):
    camera.set_mode_dial(STILL)
    choose_control(camera, guide, REC, ROW)
    looks = [('PROVIA', _check_registers(camera, OFF, 'PROVIA'))]

    def switch(name):
        look = _check_registers(camera, OFF, name)
        assert all(look != other for _, other in looks), f'{name} does not change the live registers'
        looks.append((name, look))
        _switch(camera, guide, ON)
        shown = _check_registers(camera, ON, f'{name} with the view')
        assert all(shown[offset] & mask == value for offset, (value, mask) in VIEW.items()), name
        _switch(camera, guide, OFF)
        assert _check_registers(camera, OFF, f'{name} again') == look, f'OFF did not bring back {name}'

    films._choose(camera, guide, films.NOSTALGIC)
    switch('NOSTALGIC Neg.')
    _tone_curve(camera, guide)
    switch('NOSTALGIC Neg. with TONE CURVE')
    # A film chosen while the view is on: its colours come with OFF.
    _switch(camera, guide, ON)
    films._choose(camera, guide, films.REALA)
    _check_registers(camera, ON, 'REALA ACE with the view')
    _switch(camera, guide, OFF)
    look = _check_registers(camera, OFF, 'REALA ACE')
    assert all(look != other for _, other in looks), 'REALA ACE did not reach the live registers'


def _raw_parts(data):
    """(preview JPEG, header block, sensor block) of a RAF: big-endian offset and length pairs from byte 84."""
    assert data[:8] == b'FUJIFILM', data[:16]
    offsets = struct.unpack_from('>6I', data, 84)
    return [data[start:start + length] for start, length in zip(offsets[::2], offsets[1::2])]


def _jpeg_parts(data):
    """(EXIF segment without the time and the shot number, everything after it, shot number) of a JPEG."""
    end = 4 + struct.unpack_from('>H', data, 4)[0]
    exif = bytearray(CLOCK.sub(bytes(19), data[:end]))
    directory = exif.index(MAKER_NOTE) + len(MAKER_NOTE)
    for entry in range(directory + 2, directory + 2 + 12 * struct.unpack_from('<H', exif, directory)[0], 12):
        if struct.unpack_from('<H', exif, entry)[0] == SHOT_TAG:
            shot, = struct.unpack_from('<H', exif, entry + 8)
            struct.pack_into('<H', exif, entry + 8, 0)
            return bytes(exif), data[end:], shot
    raise AssertionError('the maker note has no shot number')


def _parts(jpeg, raf):
    """({part: bytes}, shot number) of a FINE+RAW photo's two files.

    Two photos with the same settings differ in two things, and only those are blanked: the time of capture (text, in each
    EXIF and in the RAF's settings record) and the number of the shot (the maker note's tag, and a word of that record).
    """
    preview, header, sensor = _raw_parts(raf)
    parts = {'RAF file header': raf[:84] + raf[108:148], 'RAF sensor data': sensor}     # between them, offsets and lengths
    shots = []
    for name, data in (('JPEG', jpeg), ('RAF preview', preview)):
        parts[f'{name} EXIF'], parts[f'{name} picture'], shot = _jpeg_parts(data)
        shots.append(shot)
    at = 4
    for _ in range(struct.unpack_from('>I', header)[0]):
        tag, length = struct.unpack_from('>2H', header, at)
        value = bytearray(header[at + 4:at + 4 + length])
        if tag == SETTINGS_RECORD:
            assert CLOCK.search(value), 'the settings record holds no time'
            shots.append(struct.unpack_from('<H', value, SHOT_WORD)[0])
            struct.pack_into('<H', value, SHOT_WORD, 0)
            value = CLOCK.sub(bytes(19), value)
        parts[f'RAF record {tag:#x}'] = bytes(value)
        at += 4 + length
    assert at == len(header) and len(shots) == 3 and len(set(shots)) == 1, (at, len(header), shots)
    return parts, shots[0]


def _differing(one, other):
    """{part: the first places where two photos differ}"""
    return {name: [i for i, pair in enumerate(zip(one.get(name, b''), other.get(name, b''))) if pair[0] != pair[1]][:8]
            for name in sorted(one.keys() | other.keys()) if one.get(name) != other.get(name)}


def _shoot(camera, guide, value, text):
    """A FINE+RAW photo with the view on or off, and the live registers before and after it."""
    _check_registers(camera, value, f'before: {text}')
    with guide.step(text):
        photo = camera.take_photo()
    stem = photo['path'][:-4]
    jpeg, raf, *_ = camera.wait_until(lambda: files._saved(camera, stem), f'{stem} JPEG and RAF complete',
                                      instruction_limit=files.SAVE_LIMIT)
    _check_registers(camera, value, f'after: {text}')
    return _parts(jpeg, raf)


@still_capture_inputs
@walkthrough('RAW VIEW ASSIST leaves photos as they are on the X-S10', role='test')
def photos(camera, guide):
    camera.prepare_still_capture()
    camera.start_scene()
    camera._menu_choose('image_quality', 'fine_raw')
    choose_control(camera, guide, REC, ROW)
    # The first photo after power-on differs from all later ones, with the view off too: ten bytes of the settings record
    # (0x24fe to 0x2501 and 0x2d12 to 0x2d17) are zero in it, and its preview has other bytes. It is compared with nothing.
    _shoot(camera, guide, OFF, 'Take a first photo')
    off, first = _shoot(camera, guide, OFF, 'Take a photo with the view off')
    same, second = _shoot(camera, guide, OFF, 'Take another with the view off')
    _switch(camera, guide, ON)
    on, third = _shoot(camera, guide, ON, 'Take a photo with the view on')
    films._choose(camera, guide, films.NOSTALGIC)
    film, _ = _shoot(camera, guide, ON, 'Take a photo with the view on and another film')
    with guide.step('Only the time and the shot number tell the photos with the view off and on apart'):
        guide.report['photo_parts'] = dict(compared=sorted(off), off_and_off=_differing(off, same), off_and_on=_differing(off, on),
                                           films=_differing(on, film))
        assert (second, third) == (first + 1, first + 2), (first, second, third)
        assert len(off['RAF sensor data']) > 1 << 20 and len(off['JPEG picture']) > 1 << 18
        assert not _differing(off, same), ('two photos with the view off', _differing(off, same))
        assert not _differing(off, on), ('the view reached the photo', _differing(off, on))
    with guide.step('Another film changes the picture and the EXIF of both files'):
        assert {f'{name} {part}' for name in ('JPEG', 'RAF preview') for part in ('EXIF', 'picture')} <= \
            _differing(on, film).keys(), _differing(on, film)


@movie_recording_inputs
@walkthrough('RAW VIEW ASSIST stays out of movies on the X-S10', role='test')
def movie(camera, guide):
    camera.set_mode_dial(STILL)
    _set(camera, guide, ON)
    _check_registers(camera, ON, 'at the still position')
    with guide.step('Turn the mode dial to the movie position: stock\'s live view'):
        camera.set_mode_dial(MOVIE)
    _check_registers(camera, OFF, 'at the movie position')
    with guide.step('Record a movie'):
        camera.take_movie()
    _check_registers(camera, OFF, 'after the movie')
    with guide.step('Turn the mode dial back: the view is on again'):
        camera.set_mode_dial(STILL)
    assert _enabled(camera) == ON
    _check_registers(camera, ON, 'at the still position again')
    still = camera.record_mode()
    with guide.step('Start a movie with the record button at the still position: stock\'s live view'):
        _record_button(camera, still, recording=True)
    _check_registers(camera, OFF, 'while the button\'s movie records')
    with guide.step('Stop the movie: the view is on again'):
        _record_button(camera, still, recording=False)
    assert _enabled(camera) == ON
    _check_registers(camera, ON, 'after the button\'s movie')
    _set(camera, guide, OFF)
