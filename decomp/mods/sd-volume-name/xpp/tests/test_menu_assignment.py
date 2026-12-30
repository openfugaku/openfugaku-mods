"""FORMAT CARD NAME picked from a Fn button's and a Q slot's value list keeps the stored settings.

lib/menu/xpp appends every entry to FUNCTION (Fn) SETTING's and EDIT/SAVE QUICK MENU's
value lists. Each cursor move there is stock's staged preview, which stores the highlighted stock
row; choosing the entry's row hands stock's apply the field's key from the menu's last checkpoint. So
the FUNCx or QMENU field keeps its value, the rest of settings bank 0 and its mirror are as when
the popup opened (the stock outcome of choosing nothing), and the flash settings record buffers
gain no new content. The navigation is the aspect-ratio tests' (stock menu tables, physical keys).
"""
from decomp.mods.sd_volume_name.xpp.tests import card_camera
from decomp.mods.sd_volume_name.xpp.tests.test_volume_name import FIRMWARE, SETUP_LIST, SETUP_TAB, TAP, move_to, symbols_of

BUTTON_LIST, FN_LIST, FUNC_SET_TABLE = 0xe8f910, 0xe823a4, 0xeafab0
BUTTON_ROW, FN_BUTTON_ROW, AE_L = 3, 1, 5   # BUTTON/DIAL SETTING; Fn/AE-L/AF-L BUTTON SETTING; AE-L
AE_L_PROPERTY = 0x1d1                     # FUNC6_SET (fn_index_property 0xbf0620, index 5)
FN_ROWS = 36                              # 35 stock rows + FORMAT CARD NAME
QUICK_GRID, QUICK_LIST = 0xe84484, 0xebb660
QUICK_PROPERTY = 0x161                    # slot 1 (QMENU 0x161..0x170)
QUICK_ROWS = 30                           # 29 stock rows + FORMAT CARD NAME
FUNC_SET = 0x6b                           # FUNC1..8_SET, bank offsets +0x6b..+0x72
# UI_SETP_FUNCBUTTON (0x18, store dispatch 0xbbc22c): the button highlighted in Fn/AE-L/AF-L
# BUTTON SETTING. Its list previews the cursor there, so it holds AE_L once AE-L's list is open,
# and the mirror follows on leaving the menu. A stock-card control (same navigation, scrolled to
# the last stock row and back, MENU/OK; 2026-11-05) ended with bank 0 and mirror +0x6a == AE_L and
# the flash buffers unchanged.
FUNC_BUTTON = 0x6a
# Settings bank 0, its mirror and the flash settings record buffers (target persistent ranges).
SETTINGS_STATE = ((0x114c36c, 0x1728), (0xfd30a0, 0x1728), (0x107ea08, 0x2000))


def settings_state(camera):
    return [bytes(camera.board.read_physical(address, size)) for address, size in SETTINGS_STATE]


def assert_unchanged(before, after):
    for (address, _), old, new in zip(SETTINGS_STATE, before, after):
        assert old == new, (hex(address), [hex(i) for i in range(len(old)) if old[i] != new[i]][:8])


def checkpoint_counts(camera, symbols):
    """(checkpoints recorded, restores from a checkpoint, choices without one)."""
    restores = symbols['xpp_menu_preview_restores']
    return (camera.word(symbols['xpp_menu_checkpoints']), camera.word(restores), camera.word(restores + 4))


def with_button(state, button):
    """state with FUNCBUTTON at button in bank 0 and its mirror."""
    bank, mirror, flash = (bytearray(part) for part in state)
    bank[FUNC_BUTTON] = mirror[FUNC_BUTTON] = button
    return [bytes(bank), bytes(mirror), bytes(flash)]


def open_button_dial(camera):
    camera.step('EXE_M')
    camera.step('LEFT')
    for _ in range(SETUP_TAB):
        camera.step('DOWN')
    camera.step('RIGHT')
    assert camera.menu_state()[0] == SETUP_LIST
    move_to(camera, BUTTON_ROW)
    camera.step('RIGHT')
    assert camera.menu_state()[0] == BUTTON_LIST


def leave_menu(camera):
    for _ in range(8):
        if not camera.menu_state()[4]:
            return
        camera.step('DISP_B', hold=TAP)
    assert not camera.menu_state()[4], 'the menu stays open'


def test_format_card_name_from_fn_and_q_lists_keeps_the_stored_settings(mod_build):
    manifest, ffboot = mod_build
    symbols = symbols_of(manifest)
    camera = card_camera.boot(FIRMWARE, ffboot)
    try:
        # Fn: the AE-L button's value list, scrolled from its stored row to FORMAT CARD NAME.
        func = bytes(camera.board.read_physical(0x114c36c + FUNC_SET + AE_L, 1))[0]
        open_button_dial(camera)
        move_to(camera, FN_BUTTON_ROW)
        camera.step('RIGHT')
        assert camera.menu_state()[0] == FN_LIST
        move_to(camera, AE_L)
        camera.step('RIGHT')
        assert camera.menu_state()[0] == FUNC_SET_TABLE and camera.menu_state()[3] == FN_ROWS
        before = settings_state(camera)           # at popup open
        assert before[0][FUNC_BUTTON] == AE_L
        checkpoints, restored, missed = checkpoint_counts(camera, symbols)
        assert checkpoints >= 1, 'no checkpoint before the Fn list'
        print('Fn list open: checkpoints, restores, misses', checkpoints, restored, missed)
        move_to(camera, FN_ROWS - 1)
        camera.step('EXE_M', hold=TAP)
        assert checkpoint_counts(camera, symbols)[1:] == (restored + 1, missed)
        assert camera.word(symbols['xpp_menu_assign_last']) >> 16 == AE_L_PROPERTY
        assert camera.word(symbols['xpp_menu_fn_owned']) == 1 << AE_L
        leave_menu(camera)
        camera.run(300_000_000)                   # the mirror follows on leaving the menu
        assert bytes(camera.board.read_physical(0x114c36c + FUNC_SET + AE_L, 1))[0] == func
        assert_unchanged(with_button(before, AE_L), settings_state(camera))

        # Q: EDIT/SAVE QUICK MENU slot 1, scrolled from its stored row to FORMAT CARD NAME.
        open_button_dial(camera)
        move_to(camera, 0)
        camera.step('RIGHT')
        assert camera.menu_state()[0] == QUICK_GRID and camera.menu_state()[2] == 0
        camera.step('EXE_M', hold=TAP)
        assert camera.menu_state()[0] == QUICK_LIST and camera.menu_state()[3] == QUICK_ROWS
        before = settings_state(camera)           # at popup open
        checkpoints, restored, missed = checkpoint_counts(camera, symbols)
        print('Q list open: checkpoints, restores, misses', checkpoints, restored, missed)
        move_to(camera, QUICK_ROWS - 1)
        camera.step('EXE_M', hold=TAP)
        assert checkpoint_counts(camera, symbols)[1:] == (restored + 1, missed)
        assert camera.word(symbols['xpp_menu_assign_last']) >> 16 == QUICK_PROPERTY
        assert camera.word(symbols['xpp_menu_q_owned']) == 1
        assert camera.menu_state()[0] == QUICK_GRID
        leave_menu(camera)
        camera.run(300_000_000)
        assert_unchanged(before, settings_state(camera))
    finally:
        camera.board.close()
