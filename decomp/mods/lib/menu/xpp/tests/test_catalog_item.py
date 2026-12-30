"""CATALOG in SET UP > SAVE DATA SET-UP: an X70_MENU_ITEM with dynamic choices
(catalog_test/: ALPHA, then ALPHA, BRAVO, CHARLIE). Growing the catalog preserves
the next item's choices in the shared pool. The row opens on current(); a cursor
move to an allowed value calls apply() once, moving onto current() calls nothing,
a refused value is not applied, DISP/BACK restores the value from the open, and the
engine reports no bad entry. Each apply posts a callback with x70_menu_post, which runs
once on the `ui` task and asks for one x70_menu_redraw of the SET UP page (sent on a later
`ui` pass; page and cursor stay).
"""
import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_camera import available
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, cursor, step, tap, leave_menu
from decomp.mods.lib.menu.xpp.tests.test_setup_list import BANK, BANK_SIZE, SAVE_TAB, go_to, open_save_list, setup_option_table
from decomp.mods.lib.menu.xpp.tests.test_nested_pages import open_setup
from decomp.mods.lib.menu.xpp.tests.xt20_menu import SETUP_LIST

pytestmark = pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1')

ALPHA, BRAVO, CHARLIE = 0, 1, 2


def word(camera, name):
    return camera.word(camera.symbols[name])


def current(camera):
    return word(camera, 'catalog_test_current')


def applies(camera):
    return word(camera, 'catalog_test_applies')


def choice_rows(camera, entry, count):
    table = setup_option_table(camera, entry)
    rows, resources = camera.word(table + 0x10), camera.word(table + 0x14)
    assert camera.word(rows + count * 8) == 0x7ffffffe
    assert camera.word(rows + count * 8 + 4) == 0
    choices = []
    for row in range(count):
        key = camera.word(rows + row * 8)
        resource = camera.word(resources + row * 48 + 4)
        assert resource >> 24 == 0xfe
        address = camera.symbols['xpp_menu_labels'] + (resource & 0xffffff) * 32
        label = bytes(camera.board.read_physical(address, 32)).split(b'\0', 1)[0].decode()
        choices.append((key, label))
    return choices


def entry_index(camera, name):
    symbols = camera.menu_inventory['symbols']
    first = camera.word(symbols['xpp_entries']['address'])
    total = camera.word(symbols['entries']['address'])
    items = symbols['items']['address']
    wanted = camera.symbols[name]
    for index in range(total - first):
        if camera.word(items + 4 * index) == wanted:
            return first + index
    raise AssertionError(f'{name} is not enrolled')


def row_for_child(camera, table, child):
    rows = camera.word(table + 0x10)
    for row in range(256):
        if camera.word(rows + row * 8) == 0x7ffffffe:
            break
        if camera.word(rows + row * 8 + 4) == child:
            return row
    raise AssertionError(f'{child:#x} is not a child of {table:#x}')


def test_catalog_row_applies_allowed_values(setup_camera):
    camera = setup_camera
    bank = bytes(camera.board.read_physical(BANK, BANK_SIZE))
    assert current(camera) == BRAVO and applies(camera) == 0
    open_setup(camera)
    catalog = entry_index(camera, 'catalog_test_item')
    neighbor = entry_index(camera, 'lists_test_setup_item')
    assert neighbor == catalog + 1
    go_to(camera, SETUP_LIST, row_for_child(camera, SETUP_LIST, setup_option_table(camera, neighbor)))
    step(camera, 'RIGHT')
    assert camera.word(NODE) == setup_option_table(camera, neighbor)
    assert choice_rows(camera, neighbor, 2) == [(0, 'OFF'), (1, 'ON')]
    leave_menu(camera)

    open_save_list(camera)
    catalog_row = row_for_child(camera, SAVE_TAB, setup_option_table(camera, catalog))
    go_to(camera, SAVE_TAB, catalog_row)
    assert choice_rows(camera, catalog, 1) == [(0, 'ALPHA')]
    camera.board.write_physical(camera.symbols['catalog_test_count'], (3).to_bytes(4, 'little'))
    camera.run(300_000_000)                                     # the LCD lags the menu state
    camera.save(camera.root / 'catalog-row.png')
    step(camera, 'RIGHT')
    assert camera.word(NODE) == setup_option_table(camera, catalog)
    assert choice_rows(camera, catalog, 3) == [(0, 'ALPHA'), (1, 'BRAVO'), (2, 'CHARLIE')]
    assert choice_rows(camera, neighbor, 2) == [(0, 'OFF'), (1, 'ON')]
    assert cursor(camera) == BRAVO                              # opens on current()
    camera.run(300_000_000)
    camera.save(camera.root / 'catalog-popup.png')
    # The loaded aspect catalog posts a native recount before this action.
    assert word(camera, 'xt20_aspect_recounts') > 0
    counts = camera.symbols['xpp_menu_post_counts']
    redraws = camera.symbols['xpp_menu_redraw_counts']
    posted_before = [camera.word(counts + 4 * i) for i in range(3)]
    redraws_before = [camera.word(redraws + 4 * i) for i in range(2)]
    assert posted_before[0] == posted_before[2] == 0
    tap(camera, 'UP')
    assert cursor(camera) == ALPHA
    assert current(camera) == ALPHA and applies(camera) == 1    # applied once, at the move
    camera.run(50_000_000)
    assert word(camera, 'catalog_test_post_result') == 0          # posted from the ui task
    assert word(camera, 'catalog_test_posted') == 1               # and run there once
    # The settled neighboring chooser may already have posted work. This
    # action adds exactly its callback and its redraw callback, without errors.
    assert [camera.word(counts + 4 * i) - posted_before[i] for i in range(3)] == [0, 2, 0]
    assert [camera.word(redraws + 4 * i) - redraws_before[i] for i in range(2)] == [1, 0]
    assert camera.word(NODE) == setup_option_table(camera, catalog) and cursor(camera) == ALPHA
    tap(camera, 'DOWN')
    tap(camera, 'DOWN')
    assert cursor(camera) == CHARLIE
    assert word(camera, 'catalog_test_refused') >= 1
    assert current(camera) == BRAVO and applies(camera) == 2    # BRAVO applied, CHARLIE refused
    tap(camera, 'EXE_M')
    assert current(camera) == BRAVO and applies(camera) == 2    # keeping CHARLIE is refused too
    go_to(camera, SAVE_TAB, catalog_row)
    step(camera, 'RIGHT')
    assert cursor(camera) == BRAVO
    tap(camera, 'UP')
    assert current(camera) == ALPHA
    tap(camera, 'DISP_B')
    assert current(camera) == BRAVO                             # restored from the open
    leave_menu(camera)
    camera.run(300_000_000)
    assert bytes(camera.board.read_physical(BANK, BANK_SIZE)) == bank
    assert word(camera, 'xpp_menu_status') == 0
    assert word(camera, 'catalog_test_posted') == applies(camera)  # one run per post
    assert camera.word(redraws) - redraws_before[0] == applies(camera)  # one redraw per apply
    assert camera.word(redraws + 4) == redraws_before[1]             # none skipped
