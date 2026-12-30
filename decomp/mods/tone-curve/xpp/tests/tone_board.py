"""Graph-board support for the tone mods' X-T20 tests: one SD-booted card holding all three mods
(tone-curve, tone-steps, d-range-priority), native key input, stills and the emulated card's files.

The boot and key input come from the sd-volume-name tests' `card_camera` (its Camera, `boot`,
`boot_seeded` and `stock_card`); this module adds the still capture, the JPEG file list and the
menu helpers the tone tests need. The I.Q. list's table and the menu state block are the ones
lib/menu's X-T20 tests use (RECMENU_IMAGE_TBL 0xea38e4, RECMENU_TAB_TBL 0xec03a4, node +8 the
cursor row).
"""
from __future__ import annotations

import json
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[5]

from decomp.mods.sd_volume_name.xpp.tests.card_camera import Camera, available, boot, boot_seeded, stock_card, FIRMWARE  # noqa: E402

MODS = tuple(ROOT / 'decomp/mods' / name for name in ('d-range-priority', 'tone-curve', 'tone-steps'))

NODE = 0x113a880            # menu state block: +0 table, +8 cursor row, +0x10 row count
IMAGE_LIST = 0xea38e4       # RECMENU_IMAGE_TBL, the REC menu's I.Q. page
TAB_BAR = 0xec03a4          # RECMENU_TAB_TBL, the REC menu's tab column
IMAGE_TAB = 0
IMAGE_ROWS = 18             # the I.Q. page's stock rows
# Rows after the hide rule and the item placement: 0x1d/0x1e (HIGHLIGHT/SHADOW TONE) are gone,
# d-range-priority's row follows DYNAMIC RANGE (stock row 5) and tone-curve's takes 0x1d's place.
DR_ROW, TONE_ROW = 6, 8
DR_ROW_INDEX, TONE_ROW_INDEX = DR_ROW, TONE_ROW
# input_settings (0x1158d54) stores the stock keys: DR +0x58, HIGHLIGHT +0x4d0, SHADOW +0x4d1.
INPUT_SETTINGS = 0x1158d54
DR_KEY, HIGHLIGHT_KEY, SHADOW_KEY = INPUT_SETTINGS + 0x58, INPUT_SETTINGS + 0x4d0, INPUT_SETTINGS + 0x4d1
KEY_ZERO = 4                # stock key 4 is 0; keys 0..6 = +4..-2
POLL_COUNTER = 0xfdb034
MF_SELECT = ((10, 9), (10, 10))


def gpio(camera, bank, pin, high):
    camera.board.native.xpp_gpio_input('gpio', bank, pin, high)


def focus_manual(camera):
    """Set the focus selector to MF (its switch: 10.9 low, 10.10 high)."""
    gpio(camera, 10, 9, False)
    gpio(camera, 10, 10, True)
    camera.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))


def settle(camera):
    """MF and the live view's exposure: FujiMod's AE does not settle at AF-S."""
    focus_manual(camera)
    camera.run(500_000_000)


def photos(camera):
    """The JPEG paths on the card, or None while the firmware writes."""
    from fujimod._native.emulator import NativeError
    try:
        tree = json.loads(camera.board.native.card_tree('sd'))
    except NativeError:
        return None
    if tree.get('busy'):
        return None

    def files(rows):
        for row in rows:
            yield row['path']
            yield from files(row.get('children', []))
    return sorted(path for path in files(tree.get('entries', [])) if path.upper().endswith('.JPG'))


def card_files(camera):
    """The card's files as {path without its leading slash: bytes} (the tree lists folders too)."""
    tree = json.loads(camera.board.native.card_tree('sd'))

    def walk(rows):
        for row in rows:
            if row.get('kind') == 'file':
                path = row['path'].lstrip('/')
                yield path, bytes(camera.board.native.card_read('sd', path))
            yield from walk(row.get('children', []))
    return dict(walk(tree.get('entries', [])))


def shoot(camera):
    """A full press at MF (S1, S2: GPIO bank 0 bits 0/1, low pressed); the new JPEG's bytes."""
    focus_manual(camera)
    camera.run(50_000_000)
    before = photos(camera) or []
    gpio(camera, 0, 0, False)
    camera.run(20_000_000)
    gpio(camera, 0, 1, False)
    new = []
    for _ in range(60):
        camera.run(10_000_000)
        new = [path for path in (photos(camera) or []) if path not in before]
        if new:
            break
    gpio(camera, 0, 1, True)
    gpio(camera, 0, 0, True)
    assert new, 'no photo on the card'
    camera.run(200_000_000)
    return bytes(camera.board.native.card_read('sd', new[-1]))


def boot_mod_card(root, files=None):
    """The three-mod card, booted to REC; returns the camera with `.symbols` from the manifest."""
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request(MODS, target=FIRMWARE, region='located-0'))
    manifest = json.loads((build / 'manifest.json').read_text())
    xpp_mods.compose_card(FIRMWARE, build, root / 'card')
    ffboot = (root / 'card/ffboot.bin').read_bytes()
    if files is None:
        camera = boot(FIRMWARE, ffboot)
    else:
        camera = boot_seeded(FIRMWARE, ffboot, files)
    camera.symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    # The summary buffer is file-local and is absent from the public manifest.
    from elftools.elf.elffile import ELFFile
    with (build / 'mods.elf').open('rb') as stream:
        summary, = ELFFile(stream).get_section_by_name('.symtab').get_symbol_by_name('tone_curve_text')
        camera.symbols['tone_curve_text'] = summary['st_value']
    camera.root = root
    camera.run(300_000_000)
    return camera


def boot_stock_card():
    """The same firmware on a card with no mod."""
    return boot(FIRMWARE, stock_card(FIRMWARE))


def word(camera, name):
    return camera.word(camera.symbols[name])


def byte(camera, address):
    return camera.board.read_memory(address, 1, 0)[0]


def key_for(value):
    """The stock key of a whole tone value (+4..-2)."""
    return KEY_ZERO - value


def value_for(key):
    return KEY_ZERO - key


def ivalue(camera, name):
    """A struct's first signed int word, read as the firmware writes it."""
    import struct
    return struct.unpack('<i', bytes(camera.board.read_physical(camera.symbols[name], 4)))[0]


def cursor(camera):
    return camera.word(NODE + 8)


def menu_state(camera):
    return [camera.word(NODE + offset) for offset in (0, 4, 8, 0x10)] + \
           [camera.word(NODE + 0x850) & 0xff]


def step(camera, key, hold=15_000_000):
    """A menu press, done once the menu state (table, cursor, rows, open byte) changes."""
    before = camera.menu_state()
    camera.press(key, hold=hold, until=lambda: camera.menu_state() != before)


def tap(camera, key):
    """A press at the short hold the menu tests use (below the key repeat)."""
    step(camera, key, hold=9_000_000)


def leave_menu(camera):
    """DISP/BACK until the menu is closed (the REC screen again)."""
    for _ in range(8):
        if not camera.menu_state()[4]:
            return
        step(camera, 'DISP_B')


def go_to(camera, table, row):
    """UP or DOWN until the cursor is on `row` of `table` (the cursor is followed, not counted)."""
    seen = [cursor(camera)]
    for _ in range(40):
        if camera.word(NODE) == table and cursor(camera) == row:
            return
        step(camera, 'UP' if cursor(camera) > row else 'DOWN')
        seen.append(cursor(camera))
    assert camera.word(NODE) == table and cursor(camera) == row, seen


def open_image_list(camera):
    """MENU/OK, LEFT to the tab column, the I.Q. tab, RIGHT into the I.Q. list."""
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    go_to(camera, TAB_BAR, IMAGE_TAB)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == IMAGE_LIST


def image_rows(camera):
    """The I.Q. list's row keys, as the engine serves them after the hide rule and placement."""
    import struct
    address = camera.symbols['xpp_menu_entries_image_rows']
    keys = []
    for index in range(64):
        key = struct.unpack('<I', bytes(camera.board.read_physical(address + 8 * index, 4)))[0]
        if key == 0x7ffffffe:
            return keys
        keys.append(key)
    raise AssertionError('no row terminator')


@pytest.fixture(scope='module')
def camera(tmp_path_factory):
    if available() is not None:
        pytest.skip(available())
    cam = boot_mod_card(tmp_path_factory.mktemp('tone-card'))
    settle(cam)
    yield cam
    cam.board.close()


@pytest.fixture(scope='module')
def stock(tmp_path_factory):
    """One stock card boot: its unused still, then what stock itself does with DR400 and HIGHLIGHT +1."""
    if available() is not None:
        pytest.skip(available())
    cam = boot_stock_card()
    cam.root = tmp_path_factory.mktemp('tone-stock')
    settle(cam)
    cam.stills = {'stock': shoot(cam)}
    yield cam
    cam.board.close()
