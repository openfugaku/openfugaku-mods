"""The X-T20 ISO list keeps stock's transaction: previews on the move, BACK cancels.

Stock's ISO list (menu table 225, property 0x220) opens on the current value,
applies the highlighted row through its own setter as the cursor moves, keeps
one settings snapshot and puts it back when BACK closes the list; OK commits
the row and closes the list. The AUTO rows are the ISO AUTO editor's entry
rows: highlighting AUTO1 applies AUTO1, and its editor page keeps it when
BACK returns (emulator, stock X-T20 2.11 boot: opening at 200, DOWN to L100
changed the ISO setting byte and BACK restored 200; OK kept L100; highlighting
AUTO1 applied AUTO1 and OK -> AUTO page -> BACK left AUTO1).
"""
import importlib.util
import json
from pathlib import Path

import pytest

from decomp.mods.focalized_ui.tests.test_xt20_setup_handoffs_native import Menu
from decomp.mods.focalized_ui.tests.xt20_prebuilt import prebuilt_xt20_image
from decomp.mods.focalized_ui.tests.xt20_stock_tabs import STOCK_TABS
from tools import firmware_registry as registry
from tools.focalized_ui.observation import read_observation
from tools.sd_boot import xpp_mods
from tools import stock_facts

ROOT = registry.ROOT
ISO_TABLE, ISO_AUTO_TABLE = 225, 304
ISO_BANK_BYTE = 0x151     # the ISO setting's byte in settings bank 0
ISO_ROW, AUTO1_ROW, L100_ROW = 7, 23, 21
pytestmark = [pytest.mark.slow, pytest.mark.timeout(600),
              pytest.mark.focalized_ui_cpu_seconds(240)]


def helper():
    spec = importlib.util.spec_from_file_location(
        'iso_list_xt20_camera',
        ROOT / 'decomp/mods/lib/menu/xpp/tests/xt20_camera.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


@pytest.fixture(scope='module')
def prebuilt_iso_shooting(tmp_path_factory):
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition

    build = prebuilt_xt20_image()
    manifest = json.loads((build / 'manifest.json').read_text())
    target = xpp_mods.load_target('xt20-211')
    symbols = {name: int(value, 0) for name, value in target['symbols'].items()}
    symbols.update({name: int(value, 0) for name, value in manifest['symbols'].items()})
    card = tmp_path_factory.mktemp('iso-list') / 'sd-card'
    xpp_mods.compose_card('xt20-211', build, card)
    definition, assets, options = card_definition(
        resolve_boot('xt20-211'), (card / 'ffboot.bin').read_bytes(),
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
        prebuilt_iso_menu = Menu(camera, symbols)
        prebuilt_iso_menu.until(lambda: prebuilt_iso_menu.words('FM_XppFocal_probe', 4)[3])
        yield prebuilt_iso_menu, board.checkpoint(), camera.frame


@pytest.fixture
def prebuilt_iso_menu(prebuilt_iso_shooting):
    current, saved, frame = prebuilt_iso_shooting
    current.camera.board.restore_checkpoint(saved)
    current.camera.frame = frame
    return current


def state(prebuilt_iso_menu):
    words = prebuilt_iso_menu.words('FM_XppFocal_menuState', 15)
    names = ('tab row top rail rows page pages child_key child_kind raw_row raw_rows '
             'option_key option_rows option_row option_serial').split()
    return dict(zip(names, words))


def shown(prebuilt_iso_menu):
    seen = read_observation(prebuilt_iso_menu.camera.board, prebuilt_iso_menu.symbols, complete=False)
    return (bytes(seen.focused_label.utf8).split(b'\0')[0],
            bytes(seen.focused_value.utf8).split(b'\0')[0])


def iso_byte(prebuilt_iso_menu):
    return prebuilt_iso_menu.camera.board.read_physical(prebuilt_iso_menu.symbols['live_picker_bank0'] + ISO_BANK_BYTE, 1)[0]


def cursor_to(prebuilt_iso_menu, raw):
    for _ in range(30):
        if state(prebuilt_iso_menu)['raw_row'] == raw:
            return
        prebuilt_iso_menu.camera.press('DOWN' if state(prebuilt_iso_menu)['raw_row'] < raw else 'UP',
                          after=60_000_000)
        prebuilt_iso_menu.camera.run(80_000_000)
    pytest.fail(f'ISO cursor did not reach raw row {raw}: {state(prebuilt_iso_menu)}')


def open_iso(prebuilt_iso_menu):
    prebuilt_iso_menu.goto_tab(2)
    prebuilt_iso_menu.select(ISO_ROW)
    prebuilt_iso_menu.press('EXE_M')
    prebuilt_iso_menu.until(lambda: state(prebuilt_iso_menu)['child_key'] == ISO_TABLE)
    prebuilt_iso_menu.camera.run(200_000_000)


def test_iso_list_previews_the_highlighted_value_and_back_cancels(prebuilt_iso_menu):
    open_iso(prebuilt_iso_menu)
    assert state(prebuilt_iso_menu)['raw_row'] == 20
    assert shown(prebuilt_iso_menu) == (b'200', b'')
    opening = iso_byte(prebuilt_iso_menu)

    cursor_to(prebuilt_iso_menu, L100_ROW)
    assert shown(prebuilt_iso_menu)[0] == b'L100'
    # Stock applies the highlighted value at once, before OK.
    assert iso_byte(prebuilt_iso_menu) != opening

    prebuilt_iso_menu.press('DISP_B', after=300_000_000)
    prebuilt_iso_menu.camera.run(200_000_000)
    assert state(prebuilt_iso_menu)['child_key'] == 0
    assert shown(prebuilt_iso_menu) == (b'ISO', b'200')
    assert iso_byte(prebuilt_iso_menu) == opening


def test_iso_auto_row_selects_auto_and_its_editor_keeps_it(prebuilt_iso_menu):
    open_iso(prebuilt_iso_menu)
    cursor_to(prebuilt_iso_menu, AUTO1_ROW)
    assert shown(prebuilt_iso_menu)[0] == b'AUTO1'
    # The AUTO row is a value too: stock switches the ISO to AUTO1 on highlight.
    assert iso_byte(prebuilt_iso_menu) == 1

    prebuilt_iso_menu.press('EXE_M', after=250_000_000)
    prebuilt_iso_menu.camera.run(300_000_000)
    assert state(prebuilt_iso_menu)['child_key'] == ISO_AUTO_TABLE
    prebuilt_iso_menu.press('DISP_B', after=300_000_000)
    prebuilt_iso_menu.camera.run(200_000_000)
    assert state(prebuilt_iso_menu)['child_key'] == ISO_TABLE
    assert iso_byte(prebuilt_iso_menu) == 1

    prebuilt_iso_menu.press('DISP_B', after=300_000_000)
    prebuilt_iso_menu.camera.run(200_000_000)
    assert state(prebuilt_iso_menu)['child_key'] == 0
    assert shown(prebuilt_iso_menu) == (b'ISO', b'AUTO1')
    assert iso_byte(prebuilt_iso_menu) == 1


def test_iso_ok_commits_the_highlighted_value_and_closes_the_list(prebuilt_iso_menu):
    open_iso(prebuilt_iso_menu)
    cursor_to(prebuilt_iso_menu, L100_ROW)
    previewed = iso_byte(prebuilt_iso_menu)
    prebuilt_iso_menu.press('EXE_M', after=250_000_000)
    prebuilt_iso_menu.camera.run(200_000_000)
    # Stock's popup closes with OK.
    assert state(prebuilt_iso_menu)['child_key'] == 0
    assert shown(prebuilt_iso_menu) == (b'ISO', b'L100')
    assert iso_byte(prebuilt_iso_menu) == previewed
