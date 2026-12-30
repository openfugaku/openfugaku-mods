"""Steps through the X-T20's own menus for tests on xt20_camera's board: the menu state block, the
SET UP lists, the Q screen, the front dial and the settings document on the SD card."""
import json

from decomp.mods.lib.menu.xpp.tests.xt20_camera import AE_L, BANKS, FUNC_SET, MOD_FUNCTION_KEY

NODE = 0x113a880                 # the menu state block: +0 table, +4 table ID, +8 cursor row, +0x10 row count, +0x850 open
TAP = 9_000_000                  # shorter holds drop presses; 12M and longer start the key repeat in lists
SETUP_TAB, SETUP_LIST, BUTTON_LIST, FN_LIST, FUNC_SET_TABLE = 5, 0xeb1858, 0xe8f910, 0xe823a4, 0xeafab0
FN_BUTTON_ROW = 1                # "Fn/AE-L/AF-L BUTTON SETTING" under BUTTON/DIAL SETTING
QUICK_GRID, QUICK_LIST = 0xe84484, 0xebb660   # RECMENU_QMENU_SET_TBL (16 slots), RECMENU_QMENU_SELECT1_TBL
QUICK_SCREEN_ID = 2                           # the Q screen's RAM table (0xf71b44)
MOD_QUICK = MOD_FUNCTION_KEY                              # the first added row's key
AE_L_PROPERTY = 0x1d1           # fn_index_property (0xbf0620): index 5 (AE-L) -> FUNC6_SET
DIAL = 'controls-encoder-front'
SETTLE = 200_000_000
SETTINGS = 'FUJIMOD/SETTINGS.JSN'


def menu_state(camera):
    return [camera.word(NODE + offset) for offset in (0, 4, 8, 0x10)] + [camera.word(NODE + 0x850) & 0xff]


def step(camera, key, hold=15_000_000):
    """A navigation press: done once the menu node's table, cursor, rows or open byte change."""
    before = menu_state(camera)
    camera.press(key, hold=hold, until=lambda: menu_state(camera) != before)


def tap(camera, key):
    step(camera, key, hold=TAP)


def cursor(camera):
    return camera.word(NODE + 8)


def move_to(camera, row):
    """DOWN to row; the menu keeps each list's last cursor, and DOWN wraps."""
    for _ in range((row - cursor(camera)) % camera.word(NODE + 0x10)):
        tap(camera, 'DOWN')
    assert cursor(camera) == row


def stored_func(camera, index):
    return [bytes(camera.board.read_physical(bank + FUNC_SET + index, 1))[0] for bank in BANKS]


def open_func_list(camera):
    """MENU/OK on the REC screen down to the AE-L button's value list; the node is SETUP_FUNC_SET_TBL.
    The Fn list's rows are {Fn index, SETUP_FUNC_SET_TBL}, so row AE_L is the AE-L button (its value list's title is AE-L BUTTON SETTING)."""
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    for _ in range(SETUP_TAB):
        step(camera, 'DOWN')
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SETUP_LIST
    move_to(camera, 3)                                                  # BUTTON/DIAL SETTING
    step(camera, 'RIGHT')
    assert camera.word(NODE) == BUTTON_LIST
    move_to(camera, FN_BUTTON_ROW)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == FN_LIST
    move_to(camera, AE_L)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == FUNC_SET_TABLE


def leave_menu(camera):
    for _ in range(8):
        if not camera.word(NODE + 0x850) & 0xff:
            return
        tap(camera, 'DISP_B')
    assert not camera.word(NODE + 0x850) & 0xff, 'the menu stays open'


def open_quick_list(camera):
    """MENU/OK on the REC screen down to slot 1's value list; the cursor opens on the slot's value."""
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    for _ in range(SETUP_TAB):
        step(camera, 'DOWN')
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SETUP_LIST
    move_to(camera, 3)                                                  # BUTTON/DIAL SETTING
    step(camera, 'RIGHT')
    assert camera.word(NODE) == BUTTON_LIST
    move_to(camera, 0)                                                  # EDIT/SAVE QUICK MENU
    step(camera, 'RIGHT')
    assert camera.word(NODE) == QUICK_GRID and cursor(camera) == 0      # slot 1
    tap(camera, 'EXE_M')
    assert camera.word(NODE) == QUICK_LIST


def turn(camera, steps):
    camera.board.native.encoder_cycles(DIAL, steps)
    camera.run(SETTLE)


def open_quick_screen(camera):
    camera.press('K_Q', hold=9_000_000)
    assert camera.word(NODE + 4) == QUICK_SCREEN_ID
    assert camera.word(NODE + 8) == 0                                   # slot 1 under the cursor


def document(camera):
    """The parsed FUJIMOD/SETTINGS.JSN, or None while the card has none (or holds it open)."""
    try:
        return json.loads(bytes(camera.board.native.card_read('sd', SETTINGS)))
    except Exception:   # noqa: BLE001 - a missing file and a write in progress read alike
        return None


def wait(camera, condition, limit=4_000_000_000, step=200_000_000):
    """Run in steps until condition holds; False once limit instructions passed."""
    for _ in range(limit // step):
        camera.run(step)
        if condition():
            return True
    return False
