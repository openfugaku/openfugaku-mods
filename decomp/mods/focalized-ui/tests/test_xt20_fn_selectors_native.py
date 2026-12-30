"""The live Fn wheel follows stock's cursor and stock's apply/cancel transaction."""
import pytest

from decomp.mods.lib.tests import modtest
from decomp.mods.focalized_ui.tests.test_xt20_setup_handoffs_native import restore
from decomp.mods.focalized_ui.tests.xt20_fn_card import prebuilt_shooting, shooting_state
from tools.focalized_ui.observation import read_observation

pytestmark = [
    pytest.mark.slow,
    pytest.mark.focalized_ui_cpu_seconds(75),
    pytest.mark.timeout(120),
]

# Fn operation, stock table, opening raw row, stock bank byte, opening and
# DOWN-previewed values. These come from the stock Fn selector on X-T20 2.11.
SELECTORS = [
    pytest.param(0, 4, 20, 0x151, 12, 11, id='iso'),
    pytest.param(10, 6, 0, 0x160, 0, 1, id='photometry'),
    pytest.param(32, 7, 2, 0x148, 0, 1, id='self-timer'),
    pytest.param(4, 8, 0, 0x11c, 1, 2, id='image-size'),
    pytest.param(5, 9, 0, 0x11d, 0, 1, id='image-quality'),
    pytest.param(8, 10, 1, 0x12d, 1, 0, id='dynamic-range'),
    pytest.param(46, 12, 2, 0x133, 2, 0, id='grain-effect'),
    pytest.param(13, 14, 0, 0x136, 2, 3, id='af-mode'),
    pytest.param(33, 15, 0, 0x124, 0, 3, id='custom-setting'),
    pytest.param(17, 17, 4, 0x1f8, 0, 1, id='face-eye'),
    pytest.param(14, 204, 0, 0x205, 0, 1, id='af-c-custom-settings'),
    pytest.param(7, 18, 0, 0x21f, 0, 1, id='aperture'),
]
AUTO_LISTS = [
    pytest.param(0, 277, 18, 0x155, 18, 0, 'DISP_B', id='iso-auto-base'),
    pytest.param(1, 278, 4, 0x158, 4, 5, 'EXE_M', id='iso-auto-max'),
    pytest.param(2, 279, 9, 0x15b, 9, 10, 'S1', id='iso-auto-min-shutter'),
]


@pytest.fixture(scope='module')
def shooting(tmp_path_factory):
    yield from shooting_state(modtest.shared('xt20-211-tests'), tmp_path_factory)


def seed(checkpoint_and_helper, operation):
    checkpoint, helper = checkpoint_and_helper
    menu = restore(checkpoint)
    for bank in helper.BANKS:
        menu.camera.board.write_physical(bank + helper.FUNC_SET, bytes([operation]) * 8)
    return menu, helper.BANKS[0]


def menu_open(menu):
    return menu.camera.board.read_physical(menu.symbols['menu_open'], 1)[0]


def live(menu):
    return menu.words('Focalized_xt20LiveProbe', 7)


def page_title(menu):
    seen = read_observation(menu.camera.board, menu.symbols, stable=False, complete=False)
    return bytes(seen.title.utf8).split(b'\0')[0] if seen else None


def press_exit(menu, helper, key):
    if key != 'S1':
        menu.press(key)
        return
    board = menu.camera.board
    board.native.xpp_gpio_input('gpio', 0, 0, False)
    board.write_physical(helper.POLL_COUNTER, (8).to_bytes(4, 'little'))
    try:
        menu.camera.run(15_000_000)
    finally:
        board.native.xpp_gpio_input('gpio', 0, 0, True)
        board.write_physical(helper.POLL_COUNTER, (8).to_bytes(4, 'little'))


def open_fn(menu, table, raw):
    menu.camera.press('FUNCTION', hold=28_000_000, after=100_000_000)
    menu.until(lambda: live(menu)[0] and live(menu)[1] == table)
    assert menu.stock() == (table, table, raw)
    assert live(menu)[3:5] == (raw, raw)
    assert bool(live(menu)[5]) == (table not in (4, 10, 204))


@pytest.mark.parametrize('operation,table,raw,offset,initial,changed', SELECTORS)
def test_fn_wheel_apply_and_back(shooting, operation, table, raw, offset, initial, changed):
    menu, bank = seed(shooting, operation)
    board = menu.camera.board

    def value():
        return board.read_physical(bank + offset, 1)[0]

    def closed():
        return (not live(menu)[0] and not menu_open(menu)
                and not menu.words('FM_XppFocal_probe', 4)[3]
                and not menu.words('FM_FocalHost__toolkit', 1)[0])

    skips, = menu.words('FM_XppFocal_entrySceneSkips', 1)
    open_fn(menu, table, raw)
    if table in (8, 15, 17, 204):
        menu.until(lambda: menu.words('FM_XppFocal_entrySceneSkips', 1)[0] > skips)
    assert value() == initial
    menu.press('DOWN')
    menu.until(lambda: live(menu)[3] != raw and value() == changed)
    target = menu.stock()[2]
    assert live(menu)[3] == target
    menu.press('DISP_B')
    menu.until(closed)
    assert value() == initial

    open_fn(menu, table, raw)
    menu.press('DOWN')
    menu.until(lambda: live(menu)[3] == target and value() == changed)
    menu.press('EXE_M')
    menu.until(closed)
    assert value() == changed
    # Stock previews the first custom slot on entry, even after accepting C2.
    open_fn(menu, table, raw if table == 15 else target)


@pytest.mark.parametrize('section_row,table,raw,offset,initial,changed,exit_key', AUTO_LISTS)
def test_fn_iso_auto_list_apply_and_back(shooting, section_row, table, raw, offset,
                                        initial, changed, exit_key):
    menu, bank = seed(shooting, 0)
    board = menu.camera.board

    def value():
        return board.read_physical(bank + offset, 1)[0]

    open_fn(menu, 4, 20)
    for _ in range(3):
        index = live(menu)[3]
        if live(menu)[6]:
            break
        menu.press('DOWN')
        menu.until(lambda: live(menu)[3] != index)
    assert live(menu)[6]
    auto = menu.stock()[2]
    # OK selects the AUTO choice and leaves its settings to RIGHT.
    menu.press('EXE_M')
    menu.until(lambda: not live(menu)[0] and not menu_open(menu))
    assert board.read_physical(bank + 0x151, 1)[0] == 1
    menu.camera.press('FUNCTION', hold=28_000_000, after=100_000_000)
    menu.until(lambda: live(menu)[6])
    assert menu.stock() == (4, 4, auto)
    menu.press('RIGHT')
    menu.until(lambda: menu.stock()[0] == 100 and menu.focus()[2] == 100)
    assert not live(menu)[0]

    for _ in range(section_row):
        menu.press('DOWN')
    menu.until(lambda: menu.stock()[2] == section_row)
    menu.press('EXE_M')
    menu.until(lambda: menu.stock() == (table, table, raw)
               and menu.words('FM_XppFocal_menuState', 12)[11] == table)
    assert value() == initial
    # The AUTO page stays under its value list.
    menu.until(lambda: page_title(menu) == b'AUTO1')
    menu.press('DOWN')
    menu.until(lambda: value() == changed)
    assert page_title(menu) == b'AUTO1'
    menu.press('DISP_B')
    menu.until(lambda: menu.stock()[0] == 100)
    assert value() == initial

    menu.press('EXE_M')
    menu.until(lambda: menu.stock()[0] == table)
    menu.press('DOWN')
    menu.until(lambda: value() == changed)
    menu.press('EXE_M')
    menu.until(lambda: menu.stock()[0] == 100)
    assert value() == changed
    menu.press('DISP_B')
    menu.until(lambda: live(menu)[1] == 4 and menu.stock()[2] == auto)
    assert menu.stock() == (4, 4, auto)
    focused = live(menu)[3]
    menu.press('DOWN')
    menu.until(lambda: live(menu)[3] != focused)
    previewed_iso = board.read_physical(bank + 0x151, 1)[0]
    press_exit(menu, shooting[1], exit_key)
    menu.until(lambda: not live(menu)[0] and not menu_open(menu))
    assert value() == changed
    if exit_key == 'EXE_M':
        assert board.read_physical(bank + 0x151, 1)[0] == previewed_iso


def test_menu_film_picker_reopens_after_fn_back(prebuilt_shooting):
    menu, _ = seed(prebuilt_shooting, 9)  # Stock Fn FILM SIMULATION.

    def open_menu_film():
        menu.press('EXE_M', after=300_000_000)
        menu.until(lambda: menu.focus()[4] and menu.words('FM_XppFocal_probe', 4)[3])
        menu.goto_tab(0)
        menu.select(menu.words('Focalized_xt20QualityProbe', 21)[20])
        stock_tab = menu.stock()[:2]
        menu.press('EXE_M')
        menu.until(lambda: live(menu)[:2] == (2, 2))
        assert menu.stock()[:2] == stock_tab

    def closed():
        return not menu_open(menu) and not menu.words('FM_XppFocal_probe', 4)[3]

    open_menu_film()
    menu.press('DISP_B')
    menu.until(lambda: not live(menu)[0])
    assert menu_open(menu)
    menu.press('DISP_B')
    menu.until(closed)
    open_fn(menu, 11, 0)
    menu.press('DISP_B')
    menu.until(closed)
    assert not live(menu)[0]
    open_menu_film()


def test_fn_film_filter_families_use_stock_artwork(prebuilt_shooting):
    menu, _ = seed(prebuilt_shooting, 9)  # Stock Fn FILM SIMULATION.
    open_fn(menu, 11, 0)
    # The Fn parent rows carry only the title. Their unfiltered children
    # carry the 36 x 36 stock ACROS and MONOCHROME artwork.
    artwork = {6: 0xff000522, 7: 0xff00052e}
    for raw in range(1, max(artwork) + 1):
        menu.press('DOWN')
        menu.until(lambda: live(menu)[3] == raw)
        if raw in artwork:
            assert live(menu)[5:7] == (artwork[raw], 1)
