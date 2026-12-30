"""The `setup_camera` fixture restores the graph board for the
aspect-ratio mod built together with the DATE FOLDERS test mod (date_folders_test/)
the CATALOG test mod (catalog_test/) and the LISTS test mod (lists_test/), so an entry
and an item with a dynamic catalog have SAVE DATA SET-UP rows on the card, and items
have rows on the I.Q. page and the SET-UP section list. Camera, key input and the menu
navigation helpers are xt20_camera.py and xt20_menu.py here. This fixture passes
its own card image to the same REC provider."""
import functools
import json
import sys
from pathlib import Path

import pytest

from tools import firmware_registry as registry

from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, FIRMWARE, MOD as ASPECT_MOD, available
from tools import stock_facts

SETUP_MOD = Path(__file__).resolve().parent / 'date_folders_test'
CATALOG_MOD = Path(__file__).resolve().parent / 'catalog_test'
LISTS_MOD = Path(__file__).resolve().parent / 'lists_test'


@pytest.fixture(scope='session')
def setup_card(tmp_path_factory):
    reason = available()
    if reason is not None:
        pytest.skip(reason)
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    root = tmp_path_factory.mktemp('xt20-setup')
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request((ASPECT_MOD, SETUP_MOD, CATALOG_MOD, LISTS_MOD), target=FIRMWARE, region='located-0'))
    manifest = json.loads((build / 'manifest.json').read_text())
    xpp_mods.compose_card(FIRMWARE, build, root / 'card')
    return root, (root / 'card/ffboot.bin').read_bytes(), build, manifest


@pytest.fixture
def setup_camera(setup_card):
    from tools import verify_sd_boot_v1_xpp_emulator as verify

    root, ffboot, build, manifest = setup_card
    board, options, result = verify.ready_board(FIRMWARE, ffboot, 600_000_000,
                                                settle_instructions=400_000_000)
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    cam = Camera(board, facts, options['xpp_adc']['samples'])
    cam.root = root
    cam.symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    cam.menu_inventory = json.loads((build / 'menu-manifest.json').read_text())
    cam.frame = board.latest_frames.get(0)
    try:
        yield cam
    finally:
        board.close()


# Strict graph-board runs take minutes, and so can compiling a card; the default pytest timeout is 60 s.
# A test that boots the graph board (a camera or card fixture, ready_board in its module, or marked slow) or whose
# module compiles a card gets about twice the slowest measured test instead. The other tests, which read firmware
# facts and sources, keep the default: the root conftest marks any test with a timeout over 60 s slow, and the
# changed-files CI lane skips slow tests, so with every test here slow a change to lib/menu/xpp alone selected no
# test and failed CI (pytest's exit status 5).
GRAPH_BOARD_TIMEOUT = 1800
BOARD_FIXTURES = ('setup_card', 'mod_menu_card')
LONG_WORK = ('ready_board', '_build(', 'mod_ninja')


@functools.cache
def _long_module(path):
    """The module boots the board or compiles a card itself."""
    text = path.read_text(encoding='utf-8')
    return any(name in text for name in LONG_WORK)


def _long(item):
    names = getattr(item, 'fixturenames', ())
    return (any(name.endswith('camera') or name in BOARD_FIXTURES for name in names)
            or item.get_closest_marker('slow') is not None or _long_module(item.path))


def pytest_itemcollected(item):
    if not item.get_closest_marker('timeout') and _long(item):
        item.add_marker(pytest.mark.timeout(GRAPH_BOARD_TIMEOUT, method='thread'))
