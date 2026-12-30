"""The X-T20 Focal value lists keep stock's cursor transaction.

Stock's own list screens apply the value the cursor highlights while the
cursor moves. What BACK then leaves was measured on stock 2.11 boots in the
emulator (work/opencode/xt20-bug-iso-oc-02/report.md):

  DYNAMIC RANGE   table 189: the move writes the DR byte (settings bank 0
                  offset 0x12d), BACK puts the opening value back;
  ISO AUTO MAX    the AUTO1 editor's MAX. SENSITIVITY list: the move writes
                  the slot's limit byte and BACK restores it.

Focal reads one fact per table (XPP_FOCAL_LIST_PREVIEW_FACTS in
decomp/mods/targets/xt20-211.h) and gives each list the same transaction.
Each test restores the module's boot checkpoint first.
"""
import importlib.util
import json

import pytest

from decomp.mods.focalized_ui.tests.test_xt20_setup_handoffs_native import Menu
from decomp.mods.focalized_ui.tests.xt20_prebuilt import prebuilt_xt20_image
from decomp.mods.focalized_ui.tests.xt20_stock_tabs import STOCK_TABS
from tools import firmware_registry as registry
from tools.focalized_ui.observation import read_observation
from tools.sd_boot import xpp_mods
from tools import stock_facts

ROOT = registry.ROOT
BANK0 = 0x114c36c
DYNAMIC_RANGE_TABLE = 189
DYNAMIC_RANGE_BYTE = 0x12d
DYNAMIC_RANGE_ROW = 5        # I.Q. tab row (the 5-mod card's row order)
ISO_TABLE, ISO_AUTO_TABLE = 225, 304
ISO_ROW = 7                  # SHOOTING SETTING tab row
AUTO1_RAW_ROW = 23           # the stock ISO list's first AUTO row
AUTO1_MAX_BYTE = 0x158       # AUTO1's ISO limit byte in settings bank 0
AUTO1_MAX_ROW = 1            # MAX. SENSITIVITY in the ISO AUTO editor
SETUP_TAB, SOUND_SETUP_ROW = 5, 1
SOUND_SETUP_TABLE = 242
AF_BEEP_TABLE = 326
AF_BEEP_BYTE = 0x82          # AF BEEP VOL. in settings bank 0
POWER_MANAGEMENT_ROW = 4     # SET UP tab row (the 5-mod card's row order)
POWER_MANAGEMENT_TABLE = 245
AUTO_POWER_OFF_TABLE = 358
AUTO_POWER_OFF_BYTE = 0x90   # AUTO POWER OFF in settings bank 0
AUTO_POWER_OFF_OPTIONS = 6
PERFORMANCE_TABLE = 359
PERFORMANCE_BYTE = 0xF7      # PERFORMANCE in settings bank 0
PERFORMANCE_OPTIONS = 2
pytestmark = [pytest.mark.slow, pytest.mark.timeout(900),
              pytest.mark.focalized_ui_cpu_seconds(360)]


def helper():
    spec = importlib.util.spec_from_file_location(
        'list_preview_xt20_camera',
        ROOT / 'decomp/mods/lib/menu/xpp/tests/xt20_camera.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


@pytest.fixture(scope='module')
def prebuilt_list_shooting(tmp_path_factory):
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition

    build = prebuilt_xt20_image()
    manifest = json.loads((build / 'manifest.json').read_text())
    target = xpp_mods.load_target('xt20-211')
    symbols = {name: int(value, 0) for name, value in target['symbols'].items()}
    symbols.update({name: int(value, 0) for name, value in manifest['symbols'].items()})
    sd_card = tmp_path_factory.mktemp('list-preview') / 'sd-card'
    xpp_mods.compose_card('xt20-211', build, sd_card)
    definition, assets, options = card_definition(
        resolve_boot('xt20-211'), (sd_card / 'ffboot.bin').read_bytes(),
        storage_profile='profile', camera_settings={'setup': 'done', 'language': 'en'},
        card_files=STOCK_TABS)
    entry = registry.load('xt20-211')
    facts = json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())['facts']
    with make_board(definition, assets) as board:
        board.set_execution_policy('exact')
        module = helper()
        camera = module.Camera(board, facts, options['xpp_adc']['samples'])
        camera.focus_manual()
        camera.run(350_000_000)
        camera.press('EXE_M', after=340_000_000)
        prebuilt_list_menu = Menu(camera, symbols)
        prebuilt_list_menu.until(lambda: prebuilt_list_menu.words('FM_XppFocal_probe', 4)[3])
        yield prebuilt_list_menu, board.checkpoint(), camera.frame


@pytest.fixture
def prebuilt_list_menu(prebuilt_list_shooting):
    current, saved, frame = prebuilt_list_shooting
    current.camera.board.restore_checkpoint(saved)
    current.camera.frame = frame
    return current


def state(prebuilt_list_menu):
    words = prebuilt_list_menu.words('FM_XppFocal_menuState', 15)
    names = ('tab row top rail rows page pages child_key child_kind raw_row raw_rows '
             'option_key option_rows option_row option_serial').split()
    return dict(zip(names, words))


def picker(prebuilt_list_menu, minimum=2):
    """The open shared picker, once the screen has drawn its options."""
    for _ in range(240):
        view = read_observation(prebuilt_list_menu.camera.board, prebuilt_list_menu.symbols, complete=False)
        if view is not None and view.picker_node and view.options_listed >= minimum:
            return view
        prebuilt_list_menu.camera.run(5_000_000)
    pytest.fail(f'no picker: {state(prebuilt_list_menu)}')


def option_index(prebuilt_list_menu, minimum=2):
    return picker(prebuilt_list_menu, minimum).option_index


def shown(prebuilt_list_menu):
    """The focused row's label and value, once the screen has drawn it."""
    for _ in range(240):
        view = read_observation(prebuilt_list_menu.camera.board, prebuilt_list_menu.symbols, complete=False)
        if view is not None:
            return (bytes(view.focused_label.utf8).split(b'\0')[0],
                    bytes(view.focused_value.utf8).split(b'\0')[0])
        prebuilt_list_menu.camera.run(5_000_000)
    pytest.fail('no menu observation')


def byte(prebuilt_list_menu, offset):
    return prebuilt_list_menu.camera.board.read_physical(BANK0 + offset, 1)[0]


def settle(prebuilt_list_menu, instructions=250_000_000):
    prebuilt_list_menu.camera.run(instructions)


def focus_row(prebuilt_list_menu, index):
    for _ in range(30):
        if state(prebuilt_list_menu)['row'] == index:
            return
        current = state(prebuilt_list_menu)['row']
        prebuilt_list_menu.camera.press('DOWN' if current < index else 'UP', after=60_000_000)
        prebuilt_list_menu.camera.run(80_000_000)
    pytest.fail(f'row {index} not reachable: {state(prebuilt_list_menu)}')


def focus_option(prebuilt_list_menu, index, minimum=2):
    for _ in range(40):
        if option_index(prebuilt_list_menu, minimum) == index:
            return
        current = option_index(prebuilt_list_menu, minimum)
        prebuilt_list_menu.camera.press('DOWN' if current < index else 'UP', after=60_000_000)
        prebuilt_list_menu.camera.run(80_000_000)
    pytest.fail(f'option {index} not reachable: {state(prebuilt_list_menu)}')


def open_row(prebuilt_list_menu, tab, row):
    if state(prebuilt_list_menu)['child_key']:
        while state(prebuilt_list_menu)['child_key']:
            prebuilt_list_menu.press('DISP_B', after=200_000_000)
    prebuilt_list_menu.goto_tab(tab)
    settle(prebuilt_list_menu, 100_000_000)
    focus_row(prebuilt_list_menu, row)
    prebuilt_list_menu.press('EXE_M', after=60_000_000)
    settle(prebuilt_list_menu)


def move_option(prebuilt_list_menu, count):
    """One cursor step in the open picker; returns the option it reached."""
    before = picker(prebuilt_list_menu, count).option_index
    prebuilt_list_menu.camera.press('DOWN', after=60_000_000)
    settle(prebuilt_list_menu)
    after = picker(prebuilt_list_menu, count).option_index
    assert after != before, (before, after, state(prebuilt_list_menu))
    return after


def test_dynamic_range_previews_on_the_move_and_back_restores(prebuilt_list_menu):
    open_row(prebuilt_list_menu, 0, DYNAMIC_RANGE_ROW)
    assert picker(prebuilt_list_menu, 4).options_listed == 4
    opening = byte(prebuilt_list_menu, DYNAMIC_RANGE_BYTE)
    opening_value = shown(prebuilt_list_menu)[1]

    move_option(prebuilt_list_menu, 4)
    assert byte(prebuilt_list_menu, DYNAMIC_RANGE_BYTE) != opening

    prebuilt_list_menu.press('DISP_B', after=250_000_000)
    settle(prebuilt_list_menu, 300_000_000)
    assert state(prebuilt_list_menu)['child_key'] == 0
    assert byte(prebuilt_list_menu, DYNAMIC_RANGE_BYTE) == opening
    assert shown(prebuilt_list_menu) == (b'DYNAMIC RANGE', opening_value)


def test_iso_auto_max_list_previews_on_the_move_and_back_restores(prebuilt_list_menu):
    open_row(prebuilt_list_menu, 2, ISO_ROW)
    assert state(prebuilt_list_menu)['child_key'] == ISO_TABLE
    for _ in range(30):
        if state(prebuilt_list_menu)['raw_row'] == AUTO1_RAW_ROW:
            break
        prebuilt_list_menu.camera.press('DOWN', after=60_000_000)
        prebuilt_list_menu.camera.run(80_000_000)
    assert state(prebuilt_list_menu)['raw_row'] == AUTO1_RAW_ROW

    prebuilt_list_menu.press('EXE_M', after=200_000_000)
    prebuilt_list_menu.camera.run(300_000_000)
    assert state(prebuilt_list_menu)['child_key'] == ISO_AUTO_TABLE
    focus_row(prebuilt_list_menu, AUTO1_MAX_ROW)
    prebuilt_list_menu.press('EXE_M', after=150_000_000)
    settle(prebuilt_list_menu)
    count = picker(prebuilt_list_menu, 5).options_listed
    opening = byte(prebuilt_list_menu, AUTO1_MAX_BYTE)

    move_option(prebuilt_list_menu, count)
    assert byte(prebuilt_list_menu, AUTO1_MAX_BYTE) != opening

    prebuilt_list_menu.press('DISP_B', after=250_000_000)
    settle(prebuilt_list_menu, 300_000_000)
    assert state(prebuilt_list_menu)['child_key'] == ISO_AUTO_TABLE
    assert byte(prebuilt_list_menu, AUTO1_MAX_BYTE) == opening


def test_set_up_sound_list_previews_on_the_move_and_back_restores(prebuilt_list_menu):
    open_row(prebuilt_list_menu, SETUP_TAB, SOUND_SETUP_ROW)
    assert state(prebuilt_list_menu)['child_key'] == SOUND_SETUP_TABLE
    focus_row(prebuilt_list_menu, 0)                       # AF BEEP VOL.
    prebuilt_list_menu.press('EXE_M', after=150_000_000)
    settle(prebuilt_list_menu)
    count = picker(prebuilt_list_menu, 3).options_listed
    opening = byte(prebuilt_list_menu, AF_BEEP_BYTE)

    move_option(prebuilt_list_menu, count)
    assert byte(prebuilt_list_menu, AF_BEEP_BYTE) != opening

    prebuilt_list_menu.press('DISP_B', after=250_000_000)
    settle(prebuilt_list_menu, 300_000_000)
    assert state(prebuilt_list_menu)['child_key'] == SOUND_SETUP_TABLE
    assert byte(prebuilt_list_menu, AF_BEEP_BYTE) == opening


def open_power_list(prebuilt_list_menu, row):
    """SET UP > POWER MANAGEMENT (table 245), then its value list at `row`."""
    open_row(prebuilt_list_menu, SETUP_TAB, POWER_MANAGEMENT_ROW)
    assert state(prebuilt_list_menu)['child_key'] == POWER_MANAGEMENT_TABLE
    focus_row(prebuilt_list_menu, row)
    prebuilt_list_menu.press('EXE_M', after=150_000_000)
    settle(prebuilt_list_menu)
    return picker(prebuilt_list_menu, 2)


def apply_count(prebuilt_list_menu):
    """Stock's applies the module ran as OK commits (a preview stages none)."""
    return prebuilt_list_menu.words('FM_XppFocal_applies', 2)[1]


def test_auto_power_off_list_applies_on_ok(prebuilt_list_menu):
    view = open_power_list(prebuilt_list_menu, 0)
    assert state(prebuilt_list_menu)['child_key'] == POWER_MANAGEMENT_TABLE
    assert view.options_listed == AUTO_POWER_OFF_OPTIONS
    opening = byte(prebuilt_list_menu, AUTO_POWER_OFF_BYTE)
    opening_value = shown(prebuilt_list_menu)[1]

    move_option(prebuilt_list_menu, AUTO_POWER_OFF_OPTIONS)
    moved = byte(prebuilt_list_menu, AUTO_POWER_OFF_BYTE)
    moved_value = shown(prebuilt_list_menu)[1]
    assert moved != opening
    assert moved_value != opening_value

    applies = apply_count(prebuilt_list_menu)
    prebuilt_list_menu.press('EXE_M', after=150_000_000)
    settle(prebuilt_list_menu, 300_000_000)
    assert apply_count(prebuilt_list_menu) == applies + 1
    assert byte(prebuilt_list_menu, AUTO_POWER_OFF_BYTE) == moved
    assert shown(prebuilt_list_menu) == (b'AUTO POWER OFF', moved_value)

    prebuilt_list_menu.press('DISP_B', after=200_000_000)
    settle(prebuilt_list_menu, 250_000_000)
    assert byte(prebuilt_list_menu, AUTO_POWER_OFF_BYTE) == moved


def test_auto_power_off_list_restores_the_opening_value_on_back(prebuilt_list_menu):
    view = open_power_list(prebuilt_list_menu, 0)
    assert view.options_listed == AUTO_POWER_OFF_OPTIONS
    opening = byte(prebuilt_list_menu, AUTO_POWER_OFF_BYTE)
    opening_value = shown(prebuilt_list_menu)[1]

    move_option(prebuilt_list_menu, AUTO_POWER_OFF_OPTIONS)
    assert byte(prebuilt_list_menu, AUTO_POWER_OFF_BYTE) != opening
    assert shown(prebuilt_list_menu)[1] != opening_value

    prebuilt_list_menu.press('DISP_B', after=250_000_000)
    settle(prebuilt_list_menu, 300_000_000)
    assert state(prebuilt_list_menu)['child_key'] == POWER_MANAGEMENT_TABLE
    assert byte(prebuilt_list_menu, AUTO_POWER_OFF_BYTE) == opening
    assert shown(prebuilt_list_menu) == (b'AUTO POWER OFF', opening_value)


def test_performance_list_applies_and_restores_on_back(prebuilt_list_menu):
    view = open_power_list(prebuilt_list_menu, 1)
    assert view.options_listed == PERFORMANCE_OPTIONS
    opening = byte(prebuilt_list_menu, PERFORMANCE_BYTE)
    opening_value = shown(prebuilt_list_menu)[1]

    move_option(prebuilt_list_menu, PERFORMANCE_OPTIONS)
    assert byte(prebuilt_list_menu, PERFORMANCE_BYTE) != opening
    assert shown(prebuilt_list_menu)[1] != opening_value

    prebuilt_list_menu.press('DISP_B', after=250_000_000)
    settle(prebuilt_list_menu, 300_000_000)
    assert byte(prebuilt_list_menu, PERFORMANCE_BYTE) == opening
    assert shown(prebuilt_list_menu) == (b'PERFORMANCE', opening_value)
