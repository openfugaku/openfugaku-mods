"""X-T20 menu input between the shooting tabs and SET UP, and the UI mode stock is in."""

import json

import pytest
from elftools.elf.elffile import ELFFile

from decomp.mods.focalized_ui.tests.test_xt20_setup_handoffs_native import Menu
from decomp.mods.focalized_ui.tests.test_xt20_slider_apply_native import Sliders
from decomp.mods.focalized_ui.tests.xt20_prebuilt import prebuilt_xt20_image
from tools.sd_boot.xpp_mods import compose_card


pytestmark = [
    pytest.mark.slow,
    pytest.mark.focalized_ui_cpu_seconds(600),
    pytest.mark.timeout(900),
]


@pytest.fixture(scope='module')
def setup_route(tmp_path_factory):
    from tools.emulator.prepare import xpp

    build = prebuilt_xt20_image('FUJIMOD_XT20_SETUP_TEST_IMAGE')
    output = tmp_path_factory.mktemp('setup-mode')
    card = output / 'sd-card'
    compose_card('xt20-211', build, card)
    definition = xpp.card_definition
    files = {'FUJIMOD/SETTINGS.JSN': json.dumps({
        # The grouped rail steers stock before the selected page is opened.
        'ui': {'grouped_shooting_menu': True},
    }).encode()}

    clock = {}

    def prepare(*args, **kwargs):
        prepared = definition(*args, **kwargs, card_files=files)
        clock.update(prepared[2]['xpp_sub_cpu']['clock'])
        return prepared

    with pytest.MonkeyPatch.context() as patch:
        patch.setattr(xpp, 'card_definition', prepare)
        run = Sliders(dict(ffboot=(card / 'ffboot.bin').read_bytes(),
                           manifest=json.loads((build / 'manifest.json').read_text())), output)
    try:
        run.ticks_per_second = clock['ticks_per_second']
        run.camera.focus_manual()
        run.boot_to_menu()
        symbols = {**run.target_symbols, **run.symbols}
        with (build / 'mods.elf').open('rb') as stream:
            table = ELFFile(stream).get_section_by_name('.symtab')
            symbol, = table.get_symbol_by_name('FM_requested_opacity')
            symbols[symbol.name] = symbol['st_value']
        menu = Menu(run.camera, symbols)
        menu.press('LEFT')
        menu.until(lambda: menu.focus()[:2] == (0, 1))
        menu.press('UP')
        menu.until(lambda: menu.focus()[:2] == (6, 1))
        run.camera.run(700_000_000)
        assert run.state()['mode'] == 3
        checkpoint, frame = run.board.checkpoint(), run.camera.frame
        yield run, menu, checkpoint, frame
    finally:
        run.close()


def display(run):
    return dict(json.loads(run.board.native.device_states('xpp-display-output'))[0]['words'])


def opacity(run, menu):
    """The menu's opacity over live view: the one asked for and the one on the display."""
    return menu.words('FM_requested_opacity', 1)[0], display(run).get(0x340)


def move_once(menu, key):
    before = menu.focus()
    menu.camera.press(key, hold=30_000_000, after=8_000_000,
                      held_until=lambda: menu.focus() != before)


def restore(setup_route):
    run, menu, checkpoint, frame = setup_route
    run.board.restore_checkpoint(checkpoint)
    run.camera.frame = frame
    return run, menu


def tap(run, key):
    """Press KEY for 60 ms, as a finger does; the next key may follow while stock still changes mode."""
    ticks = run.ticks_per_second // 1000
    hold_key = run.camera._hold_key

    def spin(milliseconds):
        end = run.board.virtual_ticks + milliseconds * ticks
        while run.board.virtual_ticks < end:
            run.board.run(200_000)

    run.camera._hold_key = lambda *_: spin(60)
    try:
        run.camera.press(key, after=0)
    finally:
        run.camera._hold_key = hold_key
    spin(60)


@pytest.mark.parametrize('gap', [100_000_000, 400_000_000, 900_000_000], ids=['quick', 'switching', 'settled'])
def test_stock_enters_setup_with_the_page(setup_route, gap):
    """Stock's own mode change takes no keys: each press during it moves one row, and OK opens that row."""
    run, menu = restore(setup_route)
    before = opacity(run, menu)
    menu.press('UP', after=gap)
    assert menu.focus()[:2] == (5, 1)
    for key in ('RIGHT', 'DOWN', 'EXE_M'):
        tap(run, key)
    menu.until(lambda: menu.focus()[2] == 242)
    menu.until(lambda: run.state()['mode'] == 5 and run.state()['menu'] == 1)
    assert menu.focus()[:3] == (5, 0, 242)

    tap(run, 'DISP_B')
    menu.until(lambda: menu.focus()[:3] == (5, 0, 0))
    for key in ('LEFT', 'DOWN'):
        tap(run, key)
    menu.until(lambda: menu.focus()[:2] == (6, 1))
    menu.until(lambda: run.state()['mode'] == 3 and run.visible() and opacity(run, menu) == before)


@pytest.mark.parametrize('gap', [100_000_000, 400_000_000], ids=['before', 'during'])
def test_turning_back_into_setup_keeps_ok(setup_route, gap):
    """Back on SET UP while stock leaves it: the mode follows, and OK opens the row."""
    run, menu = restore(setup_route)
    menu.press('UP')
    menu.until(lambda: run.state()['mode'] == 5 and run.state()['menu'] == 1)
    run.camera.run(200_000_000)
    tap(run, 'DOWN')
    menu.until(lambda: menu.focus()[:2] == (6, 1))
    run.camera.run(gap)
    for key in ('UP', 'RIGHT', 'DOWN', 'EXE_M'):
        tap(run, key)
    menu.until(lambda: menu.focus()[:3] == (5, 0, 242))
    menu.until(lambda: run.state()['mode'] == 5 and run.state()['menu'] == 1)


def picker_page(menu):
    return menu.words('Focalized_xt20LiveProbe', 1)[0]


def test_shooting_row_opens_after_a_stock_setup_screen(setup_route):
    """A stock SET UP screen leaves stock in SET UP mode, where it hides the shooting tabs."""
    run, menu = restore(setup_route)
    menu.press('UP')
    menu.until(lambda: menu.focus()[:2] == (5, 1))
    menu.press('RIGHT')
    menu.until(lambda: menu.focus()[:2] == (5, 0))
    menu.select(6)                                  # CONNECTION SETTING
    menu.press('EXE_M')
    menu.until(lambda: menu.focus()[2] == 247)
    menu.select(1)                                  # PC AUTO SAVE SETTING, stock's own screen
    menu.press('EXE_M')
    menu.until(lambda: menu.stock()[0] == 365 and run.probe()['hidden'])
    run.camera.run(100_000_000)
    menu.press('DISP_B')
    menu.until(lambda: not run.probe()['hidden'] and menu.focus()[2] == 247)
    menu.press('DISP_B')
    menu.until(lambda: menu.focus()[:3] == (5, 0, 0))
    assert run.state()['mode'] == 5

    # Stock goes back to the shooting mode with the page, and OK is not lost.
    move_once(menu, 'LEFT')
    move_once(menu, 'DOWN')                         # MY MENU
    menu.until(lambda: menu.focus()[:2] == (6, 1))
    move_once(menu, 'DOWN')
    menu.until(lambda: menu.focus()[:2] == (0, 1))
    menu.press('RIGHT')
    menu.until(lambda: menu.focus()[:2] == (0, 0))
    menu.select(11)                                 # FILM SIMULATION, a live picker
    assert picker_page(menu) == 0
    menu.press('EXE_M')
    menu.until(lambda: run.state()['mode'] == 3 and picker_page(menu) != 0)
