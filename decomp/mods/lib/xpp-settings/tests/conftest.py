"""The module-scoped `gate_camera` fixture: one strict graph-board boot of the
menu-gate test mod (menu_idle_test/) alone. Camera, key input and the menu
navigation helpers come from the aspect-ratio X-T20 tests, as in
lib/menu/xpp/tests."""
import json
import sys
from pathlib import Path

import pytest

from tools import firmware_registry as registry

ASPECT_TESTS = Path(__file__).resolve().parents[3] / 'aspect-ratio' / 'xpp' / 'tests'

from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, FIRMWARE, available  # noqa: E402
from tools import stock_facts

GATE_MOD = Path(__file__).resolve().parent / 'menu_idle_test'


@pytest.fixture(scope='module')
def gate_camera(tmp_path_factory):
    reason = available()
    if reason is not None:
        pytest.skip(reason)
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    root = tmp_path_factory.mktemp('xt20-menu-gate')
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request((GATE_MOD,), target=FIRMWARE, region='located-0'))
    manifest = json.loads((build / 'manifest.json').read_text())
    xpp_mods.compose_card(FIRMWARE, build, root / 'card')
    board, options, result = verify.ready_board(FIRMWARE, (root / 'card/ffboot.bin').read_bytes(), 600_000_000)
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    cam = Camera(board, facts, options['xpp_adc']['samples'])
    cam.root = root
    cam.symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    cam.run(400_000_000)
    yield cam
    board.close()


# Strict graph-board runs take minutes; the default pytest timeout is 60 s.
GRAPH_BOARD_TIMEOUT = 1800


def pytest_itemcollected(item):
    if not item.get_closest_marker('timeout'):
        item.add_marker(pytest.mark.timeout(GRAPH_BOARD_TIMEOUT, method='thread'))
