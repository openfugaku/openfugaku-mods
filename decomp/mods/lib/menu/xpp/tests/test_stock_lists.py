"""Items on the other two stock lists (lists_test/; fixture `setup_camera`, conftest.py):
LIST IQ is the one row of LIST IQ PAGE, a page on lib/menu-shooting's list; the X-T20 target
defines XPP_MENU_IQ_PAGES, so the page has a row there that opens it. The REC menu's I.Q.
list has 18 stock rows, ASPECT RATIO, SHAPE & ASPECT, then LIST IQ PAGE (21 rows total); LIST
SETUP names lib/menu-setup's and gets a row after the seven section rows of the SET-UP tab. On
both, the item's row opens the item's values on current(),
a cursor move applies, MENU/OK keeps it, DISP/BACK restores the value from the open,
the settings bank stays byte-identical and the engine reports no bad entry. LIST PAGE
follows LIST SETUP there: its row opens the page, whose one row (PAGE ROW) behaves the
same, and DISP/BACK returns from the page to the SET-UP list. LIST ACTION, last on the
SET-UP list, is an action row: MENU/OK and RIGHT each call its .activate once (event 0x10),
which consumes the key, so the list stays open on the row and nothing else changes. The
action registers a key filter: it sees UP's press and release (UP still moves the cursor),
and while asked to it takes LEFT, so the list stays instead of returning to the tab bar.
The same filter records, at each UP press, what the settings-identity exports report for
LIST SETUP: its id (0x7000 + its index among the items), the item that id names, its
current choice and whether its popup is open (staged), and applies a requested choice.
"""
import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_camera import CHOOSER_TABLE, available
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, SETUP_TAB, SETUP_LIST, cursor, step, tap, leave_menu
from decomp.mods.lib.menu.xpp.tests.test_setup_list import BANK, BANK_SIZE, TAB_BAR, go_to, setup_option_table

# DISP/BACK in an open popup: TAP (9M) is at the edge where the key scan drops a press, and
# here it did once the build's timing shifted (the SET-UP walk after a 300M wait in the
# popup). 11M stays below the 12M where lists start the key repeat.
BACK = 11_000_000

pytestmark = pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1')

IMAGE_TAB, IMAGE_LIST = 0, 0xea38e4      # RECMENU_IMAGE_TBL, the REC menu's first tab
IMAGE_ROWS, SETUP_ROOT_ROWS = 20, 7     # LIST IQ PAGE is row 20 after 18 stock, ASPECT RATIO and SHAPE & ASPECT
# Entries: aspect_ratio_entry, date_folders_test, surround_view_entry, then the items by
# their own key: lists_test_image_item (1), fm_features_shooting_row, catalog_test_item,
# lists_test_setup_item, lists_test_page_row, lists_test_action_item (an item page is not
# an entry).
IMAGE_ENTRY, SETUP_ENTRY, PAGE_ENTRY = 3, 6, 7
SETUP_EXTRA = 3                         # LIST SETUP, LIST PAGE, then LIST ACTION
ACTION_ROW = SETUP_ROOT_ROWS + 2
OFF, ON = 0, 1
SETUP_SETTING = 0x7000 + SETUP_ENTRY - 3    # three XPP_MENU_ENTRY declarations precede the items


def word(camera, name):
    return camera.word(camera.symbols[name])


def open_tab(camera, tab, table):
    """MENU/OK, LEFT to the tab bar, the tab, RIGHT into its list."""
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    go_to(camera, TAB_BAR, tab)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == table


def list_page(camera, table, row):
    """The page table that a page row of a stock list opens."""
    page = camera.word(camera.word(table + 0x10) + 8 * row + 4)
    index, padding = divmod(page - camera.symbols['xpp_menu_pages'], CHOOSER_TABLE)
    assert index >= 0 and padding == 0
    return page


def check_item_row(camera, tab, table, rows, extra, entry, value, applies, name, on_page=False):
    try:
        walk_item_row(camera, tab, table, rows, extra, entry, value, applies, name, on_page)
    finally:
        leave_menu(camera)                                      # later tests start on the REC screen


def walk_item_row(camera, tab, table, rows, extra, entry, value, applies, name, on_page):
    """The item is row `rows` of the list, or with on_page the one row of the page that row opens."""
    bank = bytes(camera.board.read_physical(BANK, BANK_SIZE))
    assert word(camera, value) == OFF and word(camera, applies) == 0
    open_tab(camera, tab, table)
    assert camera.word(NODE + 0x10) == rows + extra             # test rows follow stock and framework rows
    if on_page:
        page = list_page(camera, table, rows)
        go_to(camera, table, rows)
        step(camera, 'RIGHT')
        assert camera.word(NODE) == page and camera.word(NODE + 0x10) == 1
        table, rows = page, 0
    go_to(camera, table, rows)
    camera.run(300_000_000)                                     # the LCD lags the menu state
    camera.save(camera.root / f'{name}-list.png')
    step(camera, 'RIGHT')
    assert camera.word(NODE) == setup_option_table(camera, entry)
    assert cursor(camera) == OFF                                # opens on current()
    camera.run(300_000_000)
    camera.save(camera.root / f'{name}-popup.png')
    tap(camera, 'DOWN')
    assert cursor(camera) == ON
    assert word(camera, value) == ON and word(camera, applies) == 1
    step(camera, 'EXE_M', hold=BACK)
    assert camera.word(NODE) == table and cursor(camera) == rows
    assert word(camera, value) == ON and word(camera, applies) == 1
    camera.run(300_000_000)
    camera.save(camera.root / f'{name}-list-on.png')
    go_to(camera, table, rows)
    step(camera, 'RIGHT')
    assert cursor(camera) == ON                                 # opens on the kept value
    tap(camera, 'UP')
    assert word(camera, value) == OFF
    step(camera, 'DISP_B', hold=BACK)
    assert word(camera, value) == ON                            # restored from the open
    leave_menu(camera)
    camera.run(300_000_000)
    assert bytes(camera.board.read_physical(BANK, BANK_SIZE)) == bank
    assert word(camera, 'xpp_menu_status') == 0


def test_item_row_on_the_image_quality_page(setup_camera):
    check_item_row(setup_camera, IMAGE_TAB, IMAGE_LIST, IMAGE_ROWS, 1, IMAGE_ENTRY,
                   'lists_test_image', 'lists_test_image_applies', 'image-quality', on_page=True)


def test_item_row_on_the_set_up_section_list(setup_camera):
    check_item_row(setup_camera, SETUP_TAB, SETUP_LIST, SETUP_ROOT_ROWS, SETUP_EXTRA, SETUP_ENTRY,
                   'lists_test_setup', 'lists_test_setup_applies', 'set-up')


def test_item_page_on_the_set_up_section_list(setup_camera):
    camera = setup_camera
    try:
        walk_page(camera)
    finally:
        leave_menu(camera)


def walk_page(camera):
    bank = bytes(camera.board.read_physical(BANK, BANK_SIZE))
    assert word(camera, 'lists_test_page') == OFF and word(camera, 'lists_test_page_applies') == 0
    open_tab(camera, SETUP_TAB, SETUP_LIST)
    assert camera.word(NODE + 0x10) == SETUP_ROOT_ROWS + SETUP_EXTRA
    page_row = SETUP_ROOT_ROWS + 1
    page = list_page(camera, SETUP_LIST, page_row)
    go_to(camera, SETUP_LIST, page_row)
    camera.run(300_000_000)
    camera.save(camera.root / 'page-row.png')
    step(camera, 'RIGHT')
    assert camera.word(NODE) == page and camera.word(NODE + 0x10) == 1
    camera.run(300_000_000)
    camera.save(camera.root / 'page.png')
    step(camera, 'RIGHT')
    assert camera.word(NODE) == setup_option_table(camera, PAGE_ENTRY)
    assert cursor(camera) == OFF
    tap(camera, 'DOWN')
    assert word(camera, 'lists_test_page') == ON and word(camera, 'lists_test_page_applies') == 1
    tap(camera, 'EXE_M')
    assert camera.word(NODE) == page                        # back on the page
    assert word(camera, 'lists_test_page') == ON
    camera.run(300_000_000)
    camera.save(camera.root / 'page-on.png')
    step(camera, 'DISP_B', hold=BACK)
    assert camera.word(NODE) == SETUP_LIST and cursor(camera) == page_row
    leave_menu(camera)
    camera.run(300_000_000)
    assert bytes(camera.board.read_physical(BANK, BANK_SIZE)) == bank
    assert word(camera, 'xpp_menu_status') == 0


def test_action_row_on_the_set_up_section_list(setup_camera):
    camera = setup_camera
    try:
        walk_action(camera)
    finally:
        leave_menu(camera)


def walk_action(camera):
    bank = bytes(camera.board.read_physical(BANK, BANK_SIZE))
    counts = camera.symbols['xpp_menu_activate_counts']
    assert word(camera, 'lists_test_actions') == 0
    open_tab(camera, SETUP_TAB, SETUP_LIST)
    assert camera.word(NODE + 0x10) == SETUP_ROOT_ROWS + SETUP_EXTRA
    go_to(camera, SETUP_LIST, ACTION_ROW)
    camera.run(300_000_000)
    camera.save(camera.root / 'action-row.png')
    tap(camera, 'EXE_M')
    assert word(camera, 'lists_test_actions') == 1
    assert word(camera, 'lists_test_action_event') == 0x10
    assert camera.word(NODE) == SETUP_LIST and cursor(camera) == ACTION_ROW   # consumed: no descent
    tap(camera, 'RIGHT')
    assert word(camera, 'lists_test_actions') == 2
    assert camera.word(NODE) == SETUP_LIST and cursor(camera) == ACTION_ROW
    assert [camera.word(counts + 4 * i) for i in range(3)] == [2, 2, 0]      # calls, consumed, rewritten
    camera.run(300_000_000)
    camera.save(camera.root / 'action-row-after.png')
    assert word(camera, 'lists_test_filter_status') == 0                      # registered
    up = camera.symbols['lists_test_filter_up']
    tap(camera, 'UP')
    assert cursor(camera) == ACTION_ROW - 1                                   # not taken
    assert camera.word(up) == 1 and camera.word(up + 8) == 1                  # one press, one release
    camera.board.write_physical(camera.symbols['lists_test_filter_consume'], (1).to_bytes(4, 'little'))
    tap(camera, 'LEFT')
    assert camera.word(NODE) == SETUP_LIST and cursor(camera) == ACTION_ROW - 1   # taken
    assert word(camera, 'lists_test_filter_taken') >= 2                       # press .. release
    assert word(camera, 'lists_test_filter_consume') == 0
    leave_menu(camera)
    camera.run(300_000_000)
    assert bytes(camera.board.read_physical(BANK, BANK_SIZE)) == bank
    assert word(camera, 'xpp_menu_status') == 0


def test_settings_identity_of_an_item(setup_camera):
    camera = setup_camera
    try:
        walk_settings_identity(camera)
    finally:
        leave_menu(camera)


def walk_settings_identity(camera):
    bank = bytes(camera.board.read_physical(BANK, BANK_SIZE))
    open_tab(camera, SETUP_TAB, SETUP_LIST)
    if word(camera, 'lists_test_filter_status') != 0:       # the action row registers the filter
        go_to(camera, SETUP_LIST, ACTION_ROW)
        tap(camera, 'EXE_M')
        assert word(camera, 'lists_test_filter_status') == 0
    start = word(camera, 'lists_test_setup')
    go_to(camera, SETUP_LIST, SETUP_ROOT_ROWS + 1)          # LIST PAGE, below LIST SETUP
    tap(camera, 'UP')                                       # the list: not staged
    assert cursor(camera) == SETUP_ROOT_ROWS
    assert word(camera, 'lists_test_setting_id') == SETUP_SETTING
    assert word(camera, 'lists_test_setting_named') == 1
    assert word(camera, 'lists_test_setting_current') == start
    assert word(camera, 'lists_test_setting_staged') == 0
    step(camera, 'RIGHT')                                   # LIST SETUP's popup
    assert camera.word(NODE) == setup_option_table(camera, SETUP_ENTRY)
    tap(camera, 'UP')                                       # staged while open
    assert word(camera, 'lists_test_setting_staged') == 1
    assert word(camera, 'lists_test_setting_staged_index') == word(camera, 'lists_test_setting_current')
    camera.run(100_000_000)                                 # UP's release, before the next key
    step(camera, 'DISP_B')
    assert camera.word(NODE) == SETUP_LIST
    camera.run(100_000_000)                                 # stock restores after it pops the node
    assert word(camera, 'lists_test_setup') == start        # restored from the open
    applies = word(camera, 'lists_test_setup_applies')
    other = 1 - start
    camera.board.write_physical(camera.symbols['lists_test_apply_request'], (other + 1).to_bytes(4, 'little'))
    go_to(camera, SETUP_LIST, SETUP_ROOT_ROWS + 1)
    tap(camera, 'UP')                                       # applies on the ui task
    assert word(camera, 'lists_test_apply_request') == 0
    assert word(camera, 'lists_test_setup') == other
    assert word(camera, 'lists_test_setup_applies') == applies + 1
    camera.board.write_physical(camera.symbols['lists_test_apply_request'], (start + 1).to_bytes(4, 'little'))
    go_to(camera, SETUP_LIST, SETUP_ROOT_ROWS + 1)
    tap(camera, 'UP')
    assert word(camera, 'lists_test_setup') == start
    leave_menu(camera)
    camera.run(300_000_000)
    assert bytes(camera.board.read_physical(BANK, BANK_SIZE)) == bank
    assert word(camera, 'xpp_menu_status') == 0
