"""The X-T20 recipe WB SHIFT lands as the recipe says, and the Focal WB grid
shows and sets the same value.

Stock's tuning rows count down from +9: REC_WB_TUNING_R_TBL/REC_WB_TUNING_B_TBL
row 0 is captioned "R: 9"/"B: 9" (0xe5351c/0xe53484) and row 18 "R:-9"/"B:-9",
and stock's own grid caption shows 9 - key. Reggie's Portra stores
`white_balance_red` 2 and `white_balance_blue` -4, so its apply must leave WB
AUTO's stored R key at 7 and B key at 13 (bank 0 bytes 0x102/0x103), and the
Focal WHITE BALANCE card and shift grid must read R: 2 / B: -4, not the
negation.

Each test starts from the module's REC checkpoint.
"""
import json
import struct

import pytest

from decomp.mods.focalized_ui.tests.test_xt20_setup_handoffs_native import Menu
from decomp.mods.focalized_ui.tests.xt20_prebuilt import prebuilt_xt20_image
from decomp.mods.focalized_ui.tests.xt20_stock_tabs import STOCK_TABS
from emulator.boards.boot_profile import resolve_boot
from fujimod.emulator.board import make_board
from tools import firmware_registry as registry
from tools.emulator.prepare.xpp import card_definition
from tools.focalized_ui.observation import read_observation
from tools.sd_boot import xpp_mods
from tools import stock_facts

BANK0 = 0x114c36c
WB_AUTO_R, WB_AUTO_B = 0x102, 0x103      # UI_SETP_WB_TUNING_R_AUTO/_B_AUTO in settings bank 0
RECIPE = "REGGIE'S PORTRA"
ROW_ZERO = 9
WB_ROW = 19                              # wb_row in Focalized_xt20QualityProbe (xt20_image_quality.c)
pytestmark = [pytest.mark.slow, pytest.mark.timeout(900),
              pytest.mark.focalized_ui_cpu_seconds(360)]


def read_text(prebuilt_wb_camera, address, length):
    return bytes(prebuilt_wb_camera.board.read_physical(address, length)).split(b'\0', 1)[0].decode('latin-1')


def text(field):
    return bytes(field.utf8).split(b'\0')[0].decode('latin-1')


@pytest.fixture(scope='module')
def prebuilt_wb_record(tmp_path_factory):
    build = prebuilt_xt20_image()
    manifest = json.loads((build / 'manifest.json').read_text())
    target = xpp_mods.load_target('xt20-211')
    symbols = {name: int(value, 0) for name, value in target['symbols'].items()}
    symbols.update({name: int(value, 0) for name, value in manifest['symbols'].items()})
    sd_card = tmp_path_factory.mktemp('wb-shift') / 'sd-card'
    xpp_mods.compose_card('xt20-211', build, sd_card)
    recipes = registry.ROOT / 'decomp/mods/recipes/optional/preloaded/FUJIMOD/RECIPES'
    card_files = STOCK_TABS | {f'FUJIMOD/RECIPES/{path.name}': path.read_bytes()
                  for path in sorted(recipes.glob('*.JSN'))}
    definition, assets, options = card_definition(
        resolve_boot('xt20-211'), (sd_card / 'ffboot.bin').read_bytes(), storage_profile='profile',
        camera_settings={'setup': 'done', 'language': 'en'}, card_files=card_files)
    facts = json.loads(stock_facts.firmware_file(registry.load('xt20-211'), 'facts.json').read_text())['facts']
    with make_board(definition, assets) as board:
        board.set_execution_policy('exact')
        prebuilt_wb_camera = helpers().Camera(board, facts, options['xpp_adc']['samples'])
        prebuilt_wb_camera.symbols = symbols
        prebuilt_wb_camera.focus_manual()
        prebuilt_wb_camera.run(350_000_000)
        prebuilt_wb_menu = Menu(prebuilt_wb_camera, symbols)
        prebuilt_wb_camera.press('EXE_M', after=300_000_000)     # REC menu
        prebuilt_wb_menu.goto_tab(0)
        yield prebuilt_wb_camera, prebuilt_wb_menu, board.checkpoint()
        board.close()


def helpers():
    import importlib.util
    spec = importlib.util.spec_from_file_location(
        'wb_shift_camera', registry.ROOT / 'decomp/mods/lib/menu/xpp/tests/xt20_camera.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


@pytest.fixture
def prebuilt_wb_camera(prebuilt_wb_record):
    current, saved = prebuilt_wb_record[0], prebuilt_wb_record[2]
    current.board.restore_checkpoint(saved)
    return current


def state(prebuilt_wb_camera):
    """The page the recipe dialog shows: its title and the focused row."""
    for _ in range(200):
        view = read_observation(prebuilt_wb_camera.board, prebuilt_wb_camera.symbols, complete=False)
        if view is not None:
            return text(view.title), text(view.focused_label)
        prebuilt_wb_camera.run(5_000_000)
    pytest.fail('no menu observation')


def step(prebuilt_wb_camera, prebuilt_wb_menu, name, key='DOWN', limit=40):
    for _ in range(limit):
        if name.upper() in state(prebuilt_wb_camera)[1].upper():
            return
        before = state(prebuilt_wb_camera)
        prebuilt_wb_menu.press(key)
        prebuilt_wb_camera.run(80_000_000)
        if state(prebuilt_wb_camera) == before:
            pytest.fail(f'cursor stuck before {name!r}: {state(prebuilt_wb_camera)}')
    pytest.fail(f'{name!r} not reached: {state(prebuilt_wb_camera)}')


def open_row(prebuilt_wb_camera, prebuilt_wb_menu):
    """Enter the focused row and wait for the page it opens to draw."""
    before = state(prebuilt_wb_camera)
    prebuilt_wb_camera.press('EXE_M', hold=30_000_000, after=60_000_000)
    for _ in range(15):
        prebuilt_wb_camera.run(100_000_000)
        if state(prebuilt_wb_camera) != before:
            return
    pytest.fail(f'row did not open: {state(prebuilt_wb_camera)}')


def bank(prebuilt_wb_camera, offset):
    return prebuilt_wb_camera.board.read_physical(BANK0 + offset, 1)[0]


def value(prebuilt_wb_camera, key):
    return ROW_ZERO - key


def load_recipe(prebuilt_wb_camera, prebuilt_wb_menu):
    """Open LOAD RECIPE, near the end of the page (UP wraps to it from the first row), and load RECIPE,
    which closes the menu."""
    step(prebuilt_wb_camera, prebuilt_wb_menu, 'LOAD RECIPE', key='UP')
    open_row(prebuilt_wb_camera, prebuilt_wb_menu)
    for _ in range(30):                               # the card's recipe catalog
        if struct.unpack('<i', bytes(prebuilt_wb_camera.board.read_physical(prebuilt_wb_camera.symbols['rx_count'], 4)))[0]:
            break
        prebuilt_wb_camera.run(100_000_000)
    step(prebuilt_wb_camera, prebuilt_wb_menu, RECIPE, limit=60)
    open_row(prebuilt_wb_camera, prebuilt_wb_menu)


def open_white_balance(prebuilt_wb_camera, prebuilt_wb_menu):
    """Open the WHITE BALANCE card. Its row moves as mods add rows above it, so go to the row the page publishes."""
    probe = prebuilt_wb_camera.symbols['Focalized_xt20QualityProbe']
    prebuilt_wb_menu.select(struct.unpack('<31I', prebuilt_wb_camera.board.read_physical(probe, 124))[WB_ROW])
    assert state(prebuilt_wb_camera)[1] == 'WHITE BALANCE', state(prebuilt_wb_camera)
    prebuilt_wb_menu.press('EXE_M', after=400_000_000)


def test_reggies_portra_sets_the_shift_it_names(prebuilt_wb_camera, prebuilt_wb_record):
    prebuilt_wb_menu = Menu(prebuilt_wb_camera, prebuilt_wb_record[0].symbols)
    load_recipe(prebuilt_wb_camera, prebuilt_wb_menu)

    red, blue = bank(prebuilt_wb_camera, WB_AUTO_R), bank(prebuilt_wb_camera, WB_AUTO_B)
    assert (value(prebuilt_wb_camera, red), value(prebuilt_wb_camera, blue)) == (2, -4), (hex(red), hex(blue))


def test_the_focal_white_balance_card_shows_the_recipe_shift(prebuilt_wb_camera, prebuilt_wb_record):
    prebuilt_wb_menu = Menu(prebuilt_wb_camera, prebuilt_wb_record[0].symbols)
    load_recipe(prebuilt_wb_camera, prebuilt_wb_menu)
    prebuilt_wb_camera.press('EXE_M', after=300_000_000)          # REC menu again
    prebuilt_wb_menu.goto_tab(0)
    open_white_balance(prebuilt_wb_camera, prebuilt_wb_menu)
    prebuilt_wb_camera.press('RIGHT', after=300_000_000)          # the shift grid
    probe = prebuilt_wb_camera.symbols['Focalized_xt20LiveProbe']
    for _ in range(60):
        live = struct.unpack('<16i', prebuilt_wb_camera.board.read_physical(probe, 64))
        if live[7]:
            break
        prebuilt_wb_camera.run(20_000_000)
    assert (live[12], live[13]) == (2, -4), live
    assert read_text(prebuilt_wb_camera, probe + 640, 32) == 'R:  2 B: -4'


def test_the_focal_shift_grid_moves_and_keeps_stock_direction(prebuilt_wb_camera, prebuilt_wb_record):
    prebuilt_wb_menu = Menu(prebuilt_wb_camera, prebuilt_wb_record[0].symbols)
    prebuilt_wb_menu.goto_tab(0)
    open_white_balance(prebuilt_wb_camera, prebuilt_wb_menu)
    probe = prebuilt_wb_camera.symbols['Focalized_xt20LiveProbe']

    def live():
        return struct.unpack('<16i', prebuilt_wb_camera.board.read_physical(probe, 64))

    prebuilt_wb_camera.press('RIGHT', after=300_000_000)           # the shift grid
    for _ in range(60):
        if live()[7]:
            break
        prebuilt_wb_camera.run(20_000_000)
    assert live()[7] and live()[12] == 0 and live()[13] == 0
    prebuilt_wb_camera.press('UP', after=300_000_000)              # B + 1
    assert (live()[12], live()[13]) == (0, 1), live()
    prebuilt_wb_camera.press('EXE_M', after=400_000_000)           # keep it
    assert bank(prebuilt_wb_camera, WB_AUTO_B) == ROW_ZERO - 1
    assert bank(prebuilt_wb_camera, WB_AUTO_R) == ROW_ZERO
