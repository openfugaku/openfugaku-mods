"""Exercise X-T20 menu choices and RESET's stock confirmations through native keys."""

import pytest

from decomp.mods.focalized_ui.tests.test_xt20_display_fixes_native import visible, wait_for_complete_frame
from decomp.mods.focalized_ui.tests.test_xt20_fn_selectors_native import live, open_fn, seed, shooting
from decomp.mods.focalized_ui.tests.test_xt20_setup_handoffs_native import (
                                   PROBE_CONFIRM_OPEN, PROBE_CONFIRMS, menu, open_sections, rec_checkpoint)

pytestmark = [
    pytest.mark.slow,
    pytest.mark.focalized_ui_cpu_seconds(75),
    pytest.mark.timeout(120),
]

DRIVE = ((1, 219),)
BKT = (*DRIVE, (0, 293))
RESET = ((0, 241), (7, 325))

# Route, opening and DOWN raw rows, and the measured stock bank byte.
CASES = [
    (406, 2, BKT, 1, 0, 1, 0x13c, 0, 1),
    (407, 2, BKT, 2, 0, 1, 0x13e, 0, 1),
    (409, 2, BKT, 4, 0, 1, 0x141, 0, 1),
    (294, 2, DRIVE, 2, 2, 0, 0x145, 2, 11),
    (295, 2, DRIVE, 3, 2, 0, 0x146, 7, 4),
    (296, 2, DRIVE, 4, 0, 1, 0x0fe, 2, 3),
    (200, 0, (), 16, 0, 1, 0x24f, 0, 1),
]


def settings(menu):
    return bytes(menu.camera.board.read_physical(menu.symbols['live_picker_bank0'], 0x600))


def focus(menu, table):
    if table == 200:
        wheel = live(menu)
        return wheel[3] if wheel[0] and wheel[1] == table else None
    state = menu.words('FM_XppFocal_menuState', 14)
    if state[11] == table:
        return state[13]
    if state[7] == table:
        return state[9]
    return None


@pytest.mark.parametrize(
    'table,tab,path,raw,initial,next_row,offset,opening_value,changed_value',
    CASES, ids=[str(row[0]) for row in CASES],
)
def test_menu_list_apply_and_back(
    menu, table, tab, path, raw, initial, next_row, offset, opening_value, changed_value,
):
    menu.goto_tab(tab)
    open_sections(menu, path)
    menu.select(raw)

    def opened(expected):
        menu.press('EXE_M')
        menu.until(lambda: focus(menu, table) == expected and visible(menu))
        wait_for_complete_frame(menu)
        assert menu.words('FM_XppFocal_probe', 4)[3]
        if table == 200:
            wheel = live(menu)
            assert wheel[2:5] == (7, expected, expected)
            assert wheel[5]

    def value():
        return menu.camera.board.read_physical(menu.symbols['live_picker_bank0'] + offset, 1)[0]

    before = settings(menu)
    opened(initial)
    assert value() == opening_value
    if table == 200:
        menu.press('UP')
        menu.until(lambda: focus(menu, table) == 6)
        assert live(menu)[5] == 0xff000522  # Stock ACROS badge for the seeded C7.
        menu.press('DOWN')
        menu.until(lambda: focus(menu, table) == initial)
    menu.press('DOWN')
    menu.until(lambda: focus(menu, table) == next_row and value() == changed_value)
    menu.press('DISP_B')
    menu.until(lambda: focus(menu, table) is None and visible(menu))
    if table == 200:
        # Stock restores the recalled image settings and writes its
        # no-custom-recall sentinel to the selector byte on cancel.
        restored = settings(menu)
        assert restored[:offset] + restored[offset + 1:] == before[:offset] + before[offset + 1:]
    else:
        assert settings(menu) == before

    opened(initial)
    menu.press('DOWN')
    menu.until(lambda: focus(menu, table) == next_row and value() == changed_value)
    menu.press('EXE_M')
    menu.until(lambda: focus(menu, table) is None and visible(menu))
    assert value() == changed_value


@pytest.mark.parametrize('raw', [0, 1])
def test_reset_confirmation_cancel(menu, raw):
    menu.goto_tab(5)
    open_sections(menu, RESET)
    menu.select(raw)
    wait_for_complete_frame(menu)
    assert visible(menu)
    before = settings(menu)
    confirms = menu.words('FM_XppFocal_probe', PROBE_CONFIRMS + 1)[PROBE_CONFIRMS]
    menu.press('EXE_M')
    # Stock opened its dialog; the shared confirmation window asks over the
    # page, and the page stays up with it (the dialog is not drawn).
    menu.until(lambda: menu.stock() == (325, 325, raw) and
               menu.words('FM_XppFocal_probe', PROBE_CONFIRM_OPEN + 1)[PROBE_CONFIRM_OPEN])
    assert menu.words('FM_XppFocal_probe', PROBE_CONFIRMS + 1)[PROBE_CONFIRMS] == confirms + 1
    assert visible(menu)
    menu.press('DISP_B')
    menu.until(lambda: visible(menu) and menu.focus()[2:4] == (325, raw) and
               not menu.words('FM_XppFocal_probe', PROBE_CONFIRM_OPEN + 1)[PROBE_CONFIRM_OPEN])
    assert settings(menu) == before
    # Stock's dialog took the BACK: the page owns the next one.
    menu.press('DISP_B')
    menu.until(lambda: menu.focus()[2] == 241)


def test_fn_iso_auto_description(shooting):
    menu, _ = seed(shooting, 0)
    open_fn(menu, 4, 20)
    for _ in range(3):
        if live(menu)[6]:
            break
        initial = live(menu)[3]
        menu.press('DOWN')
        menu.until(lambda: live(menu)[3] != initial)
    assert live(menu)[6]
    menu.camera.run(320_000_000)
    wait_for_complete_frame(menu)
    toolkit, = menu.words('FM_FocalHost__toolkit', 1)
    tree_offset, = menu.words('FM_FocalHost_treeOffset', 1)
    arena = menu.camera.word(toolkit + tree_offset + 12)
    text = menu.camera.word(arena + 12)
    used = menu.camera.word(arena + 20)
    captions = b' '.join(bytes(menu.camera.board.read_physical(text, used)).split())
    assert b'ISO BASE 200' in captions
    assert b'ISO LIMIT 800' in captions
    assert b'1/60 SEC' in captions
