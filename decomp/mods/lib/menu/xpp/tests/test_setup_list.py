"""DATE FOLDERS in SET UP > SAVE DATA SET-UP: an entry that also asks for a
SET-UP row (fixture `setup_camera`, the aspect-ratio mod built together with the
DATE FOLDERS test mod). The row follows the stock rows and shows the entry's
value; RIGHT opens the entry's values with the cursor on the current one, every
cursor move applies at once, MENU/OK keeps it, DISP/BACK restores the value from
the open, and reopening puts the cursor on the kept value. The settings bank
stays byte-identical: the value is RAM only.
"""
import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_camera import CHOOSER_TABLE, available
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, SETUP_TAB, SETUP_LIST, cursor, step, tap, leave_menu

pytestmark = pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1')

TAB_BAR = 0xec03a4           # RECMENU_TAB_TBL, the REC menu's tab column
SAVE_TAB = 0xeb6d80          # SETUP_SAVE_TBL: SET UP > SAVE DATA SET-UP
SAVE_ROW = 5                 # its row in SETUP_TBL
SETUP_ROWS = 6               # 4 stock rows + DATE FOLDERS + CATALOG (catalog_test)
DATE_ROW = 4                 # entries' rows first, then items'
ENTRY = 1                    # entries sort by name: aspect_ratio_entry, date_folders_test, surround_view_entry
BANK, BANK_SIZE = 0x114c36c, 0x1728    # settings bank 0
OFF, ON = 0, 1


def setup_option_table(camera, entry):
    """The address of the entry's SET-UP option table (struct menu_table)."""
    return camera.symbols['xpp_menu_setup_options'] + CHOOSER_TABLE * entry


def value(camera):
    return camera.word(camera.symbols['date_folders_test_value'])


def go_to(camera, table, row):
    """UP or DOWN until the cursor is on row of table. The menu keeps each list's cursor and
    each tab's, a press past a list's first or last row moves to the neighbouring tab rather
    than wrapping, and on the I.Q. page a press at a page boundary can change the menu state
    twice, so the cursor is followed, not counted."""
    seen = [cursor(camera)]
    for _ in range(40):
        if camera.word(NODE) == table and cursor(camera) == row:
            return
        tap(camera, 'UP' if cursor(camera) > row else 'DOWN')
        seen.append(cursor(camera))
    assert camera.word(NODE) == table and cursor(camera) == row, seen


def open_save_list(camera):
    """MENU/OK, LEFT, SET UP tab, SAVE DATA SET-UP; the node is SETUP_SAVE_TBL. The menu
    reopens on the last tab used, so the tab is reached by its cursor."""
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    go_to(camera, TAB_BAR, SETUP_TAB)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SETUP_LIST
    go_to(camera, SETUP_LIST, SAVE_ROW)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SAVE_TAB


def test_date_folders_row_in_save_data_set_up(setup_camera):
    camera = setup_camera
    bank = bytes(camera.board.read_physical(BANK, BANK_SIZE))
    assert value(camera) == OFF
    open_save_list(camera)
    assert camera.word(NODE + 0x10) == SETUP_ROWS                # the mod rows follow the stock ones
    go_to(camera, SAVE_TAB, DATE_ROW)
    camera.run(300_000_000)                                     # the LCD lags the menu state
    camera.save(camera.root / 'setup-save-list-off.png')
    step(camera, 'RIGHT')
    assert camera.word(NODE) == setup_option_table(camera, ENTRY)
    assert cursor(camera) == OFF                                # the popup opens on the value
    camera.run(300_000_000)
    camera.save(camera.root / 'setup-save-popup-off.png')
    tap(camera, 'DOWN')
    assert cursor(camera) == ON and value(camera) == ON         # the staged preview
    tap(camera, 'EXE_M')
    assert value(camera) == ON
    camera.run(300_000_000)
    camera.save(camera.root / 'setup-save-list-on.png')
    go_to(camera, SAVE_TAB, DATE_ROW)
    step(camera, 'RIGHT')
    assert cursor(camera) == ON                                 # opens on the kept value
    tap(camera, 'UP')
    assert cursor(camera) == OFF and value(camera) == OFF       # preview again
    tap(camera, 'DISP_B')
    assert value(camera) == ON                                  # restored from the open
    go_to(camera, SAVE_TAB, DATE_ROW)
    tap(camera, 'EXE_M')                                        # MENU/OK opens the values too
    assert camera.word(NODE) == setup_option_table(camera, ENTRY)
    tap(camera, 'DISP_B')
    assert value(camera) == ON
    leave_menu(camera)
    camera.run(300_000_000)
    assert bytes(camera.board.read_physical(BANK, BANK_SIZE)) == bank
    assert camera.word(camera.symbols['xpp_menu_status']) == 0


def test_save_data_set_up_leaves_the_settings_bank_untouched(setup_camera):
    """The control: entering SET UP, opening and keeping the entry's values and
    leaving the menu leaves settings bank 0 byte-identical."""
    camera = setup_camera
    bank = bytes(camera.board.read_physical(BANK, BANK_SIZE))
    open_save_list(camera)
    go_to(camera, SAVE_TAB, DATE_ROW)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == setup_option_table(camera, ENTRY)
    tap(camera, 'EXE_M')
    leave_menu(camera)
    camera.run(300_000_000)
    assert bytes(camera.board.read_physical(BANK, BANK_SIZE)) == bank
    assert camera.word(camera.symbols['xpp_menu_status']) == 0
