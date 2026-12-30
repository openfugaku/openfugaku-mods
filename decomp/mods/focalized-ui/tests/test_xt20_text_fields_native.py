"""The X-T20 stock text fields on Focal's keyboard (EDIT FILE NAME sRGB and Adobe RGB,
AUTHOR'S INFO, COPYRIGHT INFO).

Each case opens the stock field's row, which now opens lib/text-entry's keyboard over
the Focal page. The file-name fields are capitals and digits only, with the shift
locked, no space and only a digits layer (stock's own file-name keyboard has A-Z and
0-9 and nothing else); their fixed "0000.JPG" is shown after the editable part, and
Adobe RGB's leading underscore is a fixed affix (stock stores "_DSF" and lets only the
three characters after it be edited). A value is typed, accepted with the return key,
and the settings bank is compared with the field's stored form. BACK keeps the stored
value.
"""
import importlib.util
import json
import struct

import pytest

from tools import firmware_registry as registry
from tools import stock_facts

ROOT = registry.ROOT
FIRMWARE = 'xt20-211'
BANK = 0x114c36c
STRINGS = {'file_srgb': 0x266, 'file_adobe': 0x262, 'artist': 0x41b, 'copyright': 0x51b}
# FM_TextEntry_state: opened, layer, shift, focus, focus_visible, alternatives...,
# length, text[64], key_count, keys[33] of {kind, character, layer, row, left, width},
# alternatives[4], cursor, waiting, alerting, charset, prefix[16], suffix[16].
KEYS_AT, PREFIX_AT, SUFFIX_AT = 73, 279, 295
STATE_BYTES = SUFFIX_AT + 16


def _helpers():
    path = ROOT / 'decomp/mods/focalized-ui/tests/test_xt20_image_size_native.py'
    spec = importlib.util.spec_from_file_location('xt20_text_field_helpers', path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


H = _helpers()

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(1800),
              pytest.mark.timeout(2400)]


class Keyboard:
    """The published keyboard state, and a touch on a key's drawn box.

    The graph board has no contact panel, so a touch goes through the X-T20's I2C
    panel (touch_script), as focal_timing_sweep's touch() does. Key boxes follow
    Focal_TextKeyboard_keyBox for a 720x480 screen whose tray is the bottom 330
    lines."""

    SIDE, GAP, BAR_TOP, BAR_HEIGHT, TOP, ROW_GAP = 6.0, 7.0, 6.0, 38.0, 52.0, 10.0
    KEY_HEIGHT, UNIT, TRAY_TOP = 60.0, 7.15, 150.0
    SHIFT_OFF, SHIFT_ONCE, SHIFT_LOCKED = 0, 1, 2
    CHARACTER, SHIFT, DELETE, LAYER, SPACE, RETURN, CARET_LEFT, CARET_RIGHT = range(8)

    def __init__(self, camera, address):
        self.camera, self.address = camera, address

    def read(self):
        raw = bytes(self.camera.board.read_physical(self.address, STATE_BYTES))
        count = raw[72]

        def text(at):
            return raw[at:at + 16].split(b'\0')[0].decode('latin-1')

        return dict(opened=raw[0], layer=raw[1], shift=raw[2], focus=raw[3],
                    length=raw[7], text=raw[8:72].split(b'\0')[0].decode('latin-1'),
                    key_count=count, charset=raw[278], prefix=text(PREFIX_AT),
                    suffix=text(SUFFIX_AT),
                    keys=[struct.unpack_from('<BcBBBB', raw, KEYS_AT + i * 6) for i in range(count)])

    def characters(self):
        return ''.join(key[1].decode('latin-1') for key in self.read()['keys']
                       if key[0] == self.CHARACTER)

    def box(self, key):
        x = self.SIDE + key[4] * self.UNIT
        y = self.BAR_TOP if key[3] == 0 else self.TOP + (key[3] - 1) * (self.KEY_HEIGHT + self.ROW_GAP)
        height = self.BAR_HEIGHT if key[3] == 0 else self.KEY_HEIGHT
        return x, key[5] * self.UNIT - self.GAP, self.TRAY_TOP + y, height

    def tap(self, index, settle=250_000_000):
        key = self.read()['keys'][index]
        x, width, y, height = self.box(key)
        board = self.camera.board
        period = 480_000  # 100 Hz on the modeled 48 MHz board clock.
        down = board.virtual_ticks + period
        board.native.touch_script('i2c1', json.dumps([
            dict(tick=down, contact=0, phase='Down', x=int(x + width / 2), y=int(y + height / 2)),
            dict(tick=down + period, contact=0, phase='Up',
                 x=int(x + width / 2), y=int(y + height / 2)),
        ]))
        self.camera.run(settle)
        assert board.failure is None, board.failure

    def key_of(self, character):
        for index, key in enumerate(self.read()['keys']):
            if key[0] == self.CHARACTER and key[1].decode('latin-1') == character:
                return index
        raise AssertionError(('no key', character, self.characters()))

    def kind_of(self, kind):
        return next(i for i, key in enumerate(self.read()['keys']) if key[0] == kind)

    def type(self, text, settle=250_000_000):
        for character in text:
            self.tap(self.key_of(character), settle)

    def delete(self, count, settle=250_000_000):
        index = self.kind_of(self.DELETE)
        for _ in range(count):
            self.tap(index, settle)

    def accept(self, settle=400_000_000):
        self.tap(self.kind_of(self.RETURN), settle)


def _menu_state(camera):
    return camera.menu_state()


def _focus_row(camera, row, limit=40):
    """Move the page's focus to `row`; a row stock disables on this page is reached
    through the other end of the list (Focal's lists wrap)."""
    stuck = 0
    for _ in range(limit):
        current = _menu_state(camera)[1]
        if current == row:
            return
        key = 'DOWN' if current < row else 'UP'
        if stuck >= 3:
            key = 'UP' if key == 'DOWN' else 'DOWN'
        before = current
        camera.press(key, after=60_000_000)
        camera.run(250_000_000)
        stuck = stuck + 1 if _menu_state(camera)[1] == before else 0
    raise AssertionError(('row', row, _menu_state(camera)))


def _open_menu(camera):
    for _ in range(10):
        if not camera.byte('menu_open'):
            break
        camera.press('DISP_B', after=60_000_000)
        camera.run(250_000_000)
    else:
        raise AssertionError('the menu stayed open')
    H._open_menu(camera)


def _inputs(camera):
    from emulator.viewer.xpp.inputs import XppAdcInputs
    from tools.bringup.reference_inputs import _catalog_controls
    entry = registry.load(FIRMWARE)
    selected = _catalog_controls(entry, root=ROOT)
    facts = json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())['facts']
    return XppAdcInputs(camera.board, selected['physical_controls'], selected['control_ids'],
                        facts['cfgdata_location'], camera.native.samples,
                        firmware_id=FIRMWARE, body_id=selected['body']['id'],
                        connections=selected['body']['connections'])


def _tab(camera, tab):
    """Step the tab rail with the front command dial (stock order)."""
    inputs = _inputs(camera)
    for _ in range(12):
        if _menu_state(camera)[0] == tab:
            return
        inputs.turn_dial('front_command_dial', 1)
        camera.run(250_000_000)
    raise AssertionError(('tab', tab, _menu_state(camera)))


def _open_field(camera, field):
    _open_menu(camera)
    _tab(camera, 5)
    camera.run(200_000_000)
    _focus_row(camera, 5)                     # SAVE DATA SET-UP
    camera.press('EXE_M', after=60_000_000)
    camera.run(300_000_000)
    if field in ('file_srgb', 'file_adobe'):
        _focus_row(camera, 2)                 # EDIT FILE NAME
        camera.press('EXE_M', after=60_000_000)
        camera.run(300_000_000)
        if field == 'file_adobe':
            _focus_row(camera, 1)             # the Adobe RGB row
        camera.press('EXE_M', after=60_000_000)   # sRGB / Adobe RGB row
        camera.run(300_000_000)
    else:
        _focus_row(camera, 3)                 # COPYRIGHT INFO
        camera.press('EXE_M', after=60_000_000)
        camera.run(300_000_000)
        _focus_row(camera, 1 if field == 'artist' else 2)
        camera.press('EXE_M', after=60_000_000)
        camera.run(300_000_000)


def _bank(camera, offset, size=8):
    return bytes(camera.board.read_memory(BANK + offset, size, 0))


@pytest.fixture(scope='module')
def text_camera(tmp_path_factory):
    out = tmp_path_factory.mktemp('xt20-text-fields')
    ffboot, symbols = H._card(H._request('focalized-ui'), out, 'card')
    with H._camera(ffboot, symbols) as camera:
        camera.native.root = out
        camera.keyboard = Keyboard(camera, symbols['FM_TextEntry_state'])
        yield camera


def test_edit_file_name_srgb_capitals_only_and_commit(text_camera):
    camera = text_camera
    _open_field(camera, 'file_srgb')
    keyboard = camera.keyboard
    state = keyboard.read()
    assert state['opened'], state
    assert state['text'] == 'DSCF', state['text']
    # the name layout: capitals and digits, shift locked, no lower case, no space,
    # no symbols
    assert state['charset'] == 1, state['charset']
    assert state['shift'] == keyboard.SHIFT_LOCKED, state['shift']
    assert state['suffix'] == '0000.JPG' and state['prefix'] == '', state
    assert set(keyboard.characters()) == set('ABCDEFGHIJKLMNOPQRSTUVWXYZ'), \
        keyboard.characters()
    assert all(key[0] != keyboard.SPACE and key[0] != keyboard.SHIFT for key in state['keys'])
    with pytest.raises(AssertionError):
        keyboard.key_of('a')
    with pytest.raises(AssertionError):
        keyboard.key_of('_')
    # the digit layer is digits only (no punctuation)
    digits = keyboard.kind_of(keyboard.LAYER)
    keyboard.tap(digits)
    assert set(keyboard.characters()) == set('0123456789'), keyboard.characters()
    back = keyboard.kind_of(keyboard.LAYER)
    keyboard.tap(back)
    assert set(keyboard.characters()) == set('ABCDEFGHIJKLMNOPQRSTUVWXYZ')

    keyboard.delete(4)
    assert keyboard.read()['text'] == '', keyboard.read()['text']
    keyboard.type('ASDF')
    assert keyboard.read()['text'] == 'ASDF', keyboard.read()['text']
    keyboard.type('A')                        # the field is full: nothing more fits
    assert keyboard.read()['text'] == 'ASDF', keyboard.read()['text']
    keyboard.accept()
    assert not keyboard.read()['opened']
    assert _bank(camera, STRINGS['file_srgb'], 4) == b'ASDF', _bank(camera, STRINGS['file_srgb'])

    # Reopen: the keyboard reads the stored value back through stock's getter.
    _open_field(camera, 'file_srgb')
    assert camera.keyboard.read()['text'] == 'ASDF', camera.keyboard.read()['text']
    # BACK leaves the stored value as it is.
    camera.press('DISP_B', after=60_000_000)
    camera.run(300_000_000)
    assert not camera.keyboard.read()['opened']
    assert _bank(camera, STRINGS['file_srgb'], 4) == b'ASDF', _bank(camera, STRINGS['file_srgb'])


def test_author_info_types_commits_and_reopens(text_camera):
    camera = text_camera
    _open_field(camera, 'artist')
    keyboard = camera.keyboard
    state = keyboard.read()
    assert state['opened'], state
    assert state['text'] == '', state['text']
    assert state['charset'] == 0, state['charset']
    # the whole keyboard: lower case now, and the shift key offers capitals
    assert 'q' in keyboard.characters(), keyboard.characters()
    assert keyboard.kind_of(keyboard.SHIFT) >= 0
    keyboard.type('qwer')
    assert keyboard.read()['text'] == 'qwer', keyboard.read()['text']
    keyboard.accept()
    # stock's setter zero-fills the property and copies the text: the stored field is
    # the text and zeros to its width
    assert _bank(camera, STRINGS['artist'], 0x20) == b'qwer' + bytes(0x1c), \
        _bank(camera, STRINGS['artist'], 0x20)
    _open_field(camera, 'artist')
    assert camera.keyboard.read()['text'] == 'qwer', camera.keyboard.read()['text']
    camera.press('DISP_B', after=60_000_000)
    camera.run(300_000_000)
    assert not camera.keyboard.read()['opened']
    assert _bank(camera, STRINGS['artist'], 4) == b'qwer', _bank(camera, STRINGS['artist'])


def test_copyright_info_types_commits_and_reopens(text_camera):
    camera = text_camera
    _open_field(camera, 'copyright')
    keyboard = camera.keyboard
    assert keyboard.read()['text'] == '', keyboard.read()['text']
    assert keyboard.read()['charset'] == 0, keyboard.read()['charset']
    keyboard.type('asdf')
    keyboard.accept()
    assert _bank(camera, STRINGS['copyright'], 0x20) == b'asdf' + bytes(0x1c), \
        _bank(camera, STRINGS['copyright'], 0x20)
    _open_field(camera, 'copyright')
    assert camera.keyboard.read()['text'] == 'asdf', camera.keyboard.read()['text']
    camera.press('DISP_B', after=60_000_000)
    camera.run(300_000_000)
    assert not camera.keyboard.read()['opened']
    assert _bank(camera, STRINGS['copyright'], 4) == b'asdf' 
