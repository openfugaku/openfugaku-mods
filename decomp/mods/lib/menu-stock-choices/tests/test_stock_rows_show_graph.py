"""lib/menu-stock-choices on the graph board: rows shown at run time (xpp_menu_stock_show,
../README.md). Runs after test_stock_rows_restore_graph.py on the same boot (fixture
`stock_camera`, conftest.py). The test mod shows a count on the next UI event in REC after
the test writes it (stock_test_show_request); a half press (S1) makes one:

1. with FINE selected, 1, 0 and 2 shown rows give an I.Q. popup of 6, 5 and 7 rows; a count
   above the declaration's 2 is refused and changes nothing;
2. ULTRAFINE+RAW committed is saved to the card file; with the mod's value cleared, as a
   start restore the mod refused leaves it, hiding its row restores nothing, and showing it
   again applies the saved value once more (stock writes suppressed: the bank keeps
   FINE+RAW).
"""
import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_camera import available
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, cursor, leave_menu, step, tap
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR, go_to
from decomp.mods.lib.menu_stock_choices.tests.test_stock_rows_restore_graph import SETTINGS, card_file, stock_choice_values

pytestmark = pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1')

BANK, QUALITY_BYTE = 0x114c36c, 0x11d
FINE, FINE_RAW, ULTRA_RAW = 0, 2, 7
IMAGE_TAB, IMAGE_LIST, QUALITY_ROW, RECMENU_QUALITY = 0, 0xea38e4, 1, 0xec1c60
STOCK_ROWS = 5
SHOW_REFUSED = 256


def word(camera, name):
    return camera.word(camera.symbols[name])


def write_word(camera, name, value):
    camera.board.write_physical(camera.symbols[name], value.to_bytes(4, 'little'))


def stored(camera):
    return bytes(camera.board.read_physical(BANK + QUALITY_BYTE, 1))[0]


def open_popup(camera):
    leave_menu(camera)
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    go_to(camera, TAB_BAR, IMAGE_TAB)
    step(camera, 'RIGHT')
    go_to(camera, IMAGE_LIST, QUALITY_ROW)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == RECMENU_QUALITY
    return camera.word(NODE + 0x10)


def choose(camera, row):
    rows = open_popup(camera)
    for _ in range(2 * rows):                  # DOWN wraps; a tap can be lost while drawing
        if cursor(camera) == row:
            break
        tap(camera, 'DOWN')
    assert cursor(camera) == row, (cursor(camera), rows)
    tap(camera, 'EXE_M')
    camera.run(100_000_000)
    leave_menu(camera)


def popup_rows(camera):
    rows = open_popup(camera)
    leave_menu(camera)
    return rows


def show(camera, count):
    """The test mod's xpp_menu_stock_show(IMAGE QUALITY, count) on a UI event in REC."""
    leave_menu(camera)
    shows = word(camera, 'stock_test_shows')
    write_word(camera, 'stock_test_show_request', count + 1)
    half = lambda pressed: camera.board.native.xpp_gpio_input('gpio', 0, 0, not pressed)
    for _ in range(4):                         # a half press: S1 events reach the UI task
        half(True)
        camera.run(30_000_000)
        half(False)
        for _ in range(10):
            camera.run(20_000_000)
            if word(camera, 'stock_test_shows') != shows:
                break
        if word(camera, 'stock_test_shows') != shows:
            break
    assert word(camera, 'stock_test_shows') == shows + 1, 'no UI event in REC ran the request'
    return camera.word(camera.symbols['stock_test_show_result'])


def test_graph_shown_rows_follow_the_count(stock_camera):
    camera = stock_camera
    choose(camera, FINE)
    assert word(camera, 'stock_test_enabled') == 0
    for count in (1, 0, 2):
        assert show(camera, count) == 0, count
        assert popup_rows(camera) == STOCK_ROWS + count, count
    assert word(camera, 'xpp_menu_stock_status') == 0
    assert show(camera, 3) == 0xffffffff                 # -1: above the declaration
    assert word(camera, 'xpp_menu_stock_status') == SHOW_REFUSED
    write_word(camera, 'xpp_menu_stock_status', 0)
    assert popup_rows(camera) == STOCK_ROWS + 2


def test_graph_showing_a_row_again_restores_its_saved_value(stock_camera):
    camera = stock_camera
    choose(camera, STOCK_ROWS + 1)                       # ULTRAFINE+RAW over FINE+RAW
    assert (word(camera, 'stock_test_enabled'), word(camera, 'stock_test_value')) == (1, ULTRA_RAW)
    document = None
    for _ in range(40):
        camera.run(50_000_000)
        document = card_file(camera, SETTINGS)
        if document and stock_choice_values(document).get('image_quality') == 'ultra_fine_raw':
            break
    assert stock_choice_values(document) == {'image_quality': 'ultra_fine_raw'}
    write_word(camera, 'stock_test_enabled', 0)          # as a refused start restore leaves it
    restored = word(camera, 'x70_stock_choices_restored')
    assert show(camera, 1) == 0
    assert word(camera, 'stock_test_enabled') == 0
    assert word(camera, 'x70_stock_choices_restored') == restored
    assert show(camera, 2) == 0
    assert (word(camera, 'stock_test_enabled'), word(camera, 'stock_test_value')) == (1, ULTRA_RAW)
    assert word(camera, 'x70_stock_choices_restored') == restored + 1
    assert stored(camera) == FINE_RAW
    assert word(camera, 'xpp_menu_stock_status') == 0
    choose(camera, FINE)
