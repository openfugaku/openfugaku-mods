"""The session-scoped `shape_camera` fixture: one strict graph-board boot of the
shape_test mod (lib/shape-state and the framing over live view on the X-T20 2.11) alone. Camera, key
input and menu navigation helpers come from the aspect-ratio and lib/menu X-T20 tests."""
import json
from pathlib import Path

import pytest

from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods
from decomp.tools import mod_ninja_xpp

MODS = Path(__file__).resolve().parents[4]
from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, FIRMWARE, available  # noqa: E402
from tools import stock_facts

SHAPE_MOD = Path(__file__).resolve().parent / 'shape_test'


@pytest.fixture(scope='session')
def shape_camera(tmp_path_factory):
    reason = available()
    if reason is not None:
        pytest.skip(reason)
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    root = tmp_path_factory.mktemp('xt20-shape')
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request(
        (SHAPE_MOD,), region='located-0', mode='image', target=FIRMWARE))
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
