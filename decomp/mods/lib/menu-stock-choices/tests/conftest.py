"""The session-scoped `stock_camera` fixture: one strict graph-board boot of the MENU STOCK
CHOICES TEST mod (stock_test/) alone, at MF, with every bank's AE-L function (FUNC6_SET) set
to IMAGE QUALITY (stored value 5) and the other Fn buttons to IMAGE SIZE, as the aspect-ratio
port's fixture does: the power-on AE-L function (AE lock) never reaches fn_button_press.
Camera, key input and menu navigation helpers come from the aspect-ratio and lib/menu X-T20
tests."""
import json
from pathlib import Path

import pytest

from tools import firmware_registry as registry

MODS = Path(__file__).resolve().parents[3]
from decomp.mods.lib.menu.xpp.tests.xt20_camera import AE_L, BANKS, FUNC_SET, IMAGE_SIZE, Camera, FIRMWARE, available  # noqa: E402
from tools import stock_facts

STOCK_MOD = Path(__file__).resolve().parent / 'stock_test'
IMAGE_QUALITY_FUNCTION = 5     # FUNCx stored value of IMAGE QUALITY (conv table 0x1cc, row key 0xb)


@pytest.fixture(scope='session')
def stock_camera(tmp_path_factory):
    reason = available()
    if reason is not None:
        pytest.skip(reason)
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    root = tmp_path_factory.mktemp('xt20-stock-choices')
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request((STOCK_MOD,), target=FIRMWARE, region='located-0'))
    manifest = json.loads((build / 'manifest.json').read_text())
    xpp_mods.compose_card(FIRMWARE, build, root / 'card')
    board, options, result = verify.ready_board(FIRMWARE, (root / 'card/ffboot.bin').read_bytes(), 600_000_000)
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    cam = Camera(board, facts, options['xpp_adc']['samples'])
    cam.root = root
    cam.symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    cam.focus_manual()
    cam.run(900_000_000)
    functions = [IMAGE_SIZE] * 8
    functions[AE_L] = IMAGE_QUALITY_FUNCTION
    for bank in BANKS:
        board.write_physical(bank + FUNC_SET, bytes(functions))
    yield cam
    board.close()


# Strict graph-board runs take minutes; the default pytest timeout is 60 s.
GRAPH_BOARD_TIMEOUT = 1800


def pytest_itemcollected(item):
    if 'graph' in item.name and not item.get_closest_marker('timeout'):
        item.add_marker(pytest.mark.timeout(GRAPH_BOARD_TIMEOUT, method='thread'))
