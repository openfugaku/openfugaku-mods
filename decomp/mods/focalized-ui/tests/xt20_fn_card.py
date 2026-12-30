"""Compose and boot the X-T20 card for Fn selector checks."""
import importlib.util
import json

import pytest

from tools import firmware_registry as registry
from decomp.mods.focalized_ui.tests.test_xt20_setup_handoffs_native import Menu
from decomp.mods.focalized_ui.tests.xt20_prebuilt import prebuilt_xt20_image
from decomp.mods.focalized_ui.tests.xt20_stock_tabs import STOCK_TABS
from tools import stock_facts


def shooting_state(build, tmp_path_factory):
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition
    from tools.sd_boot.xpp_mods import compose_card, load_target

    manifest = json.loads((build / 'manifest.json').read_text())
    symbols = {name: int(value, 0) for name, value in load_target('xt20-211')['symbols'].items()}
    symbols.update({name: int(value, 0) for name, value in manifest['symbols'].items()})
    sd_card = tmp_path_factory.mktemp('fn-selectors') / 'sd-card'
    compose_card('xt20-211', build, sd_card)
    definition, assets, options = card_definition(
        resolve_boot('xt20-211'), (sd_card / 'ffboot.bin').read_bytes(),
        storage_profile='profile', camera_settings={'setup': 'done', 'language': 'en'},
        card_files=STOCK_TABS)
    path = registry.ROOT / 'decomp/mods/lib/menu/xpp/tests/xt20_camera.py'
    spec = importlib.util.spec_from_file_location('fn_selector_xt20_camera', path)
    helper = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(helper)
    entry = registry.load('xt20-211')
    facts = json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())['facts']
    with make_board(definition, assets) as board:
        board.set_execution_policy('exact')
        camera = helper.Camera(board, facts, options['xpp_adc']['samples'])
        camera.run(350_000_000)
        yield (Menu(camera, symbols), board.checkpoint(), camera.frame), helper


@pytest.fixture(scope='module')
def prebuilt_shooting(tmp_path_factory):
    yield from shooting_state(prebuilt_xt20_image(), tmp_path_factory)
