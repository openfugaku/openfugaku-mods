"""Session fixtures for the sd-volume-name X-T20 tests: one build of the mod
card, and one stock format as the reference."""
import json
import sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent

from decomp.mods.sd_volume_name.xpp.tests import card_camera  # noqa: E402


@pytest.fixture(scope='session')
def mod_build(tmp_path_factory):
    """Build and compose the mod card once; returns (manifest, ffboot bytes)."""
    reason = card_camera.available()
    if reason:
        pytest.skip(reason)
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    root = tmp_path_factory.mktemp('sd-volume-name')
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request((card_camera.MOD,), target=card_camera.FIRMWARE, region='located-0'))
    manifest = json.loads((build / 'manifest.json').read_text())
    xpp_mods.compose_card(card_camera.FIRMWARE, build, root / 'card')
    return manifest, (root / 'card/ffboot.bin').read_bytes()


@pytest.fixture(scope='session')
def stock_format():
    """The stock card formatted by the stock firmware: its sectors."""
    reason = card_camera.available()
    if reason:
        pytest.skip(reason)
    camera = card_camera.boot(card_camera.FIRMWARE, card_camera.stock_card(card_camera.FIRMWARE))
    try:
        camera.format()
        camera.wait_for_format()
        return camera.card_layout()
    finally:
        camera.board.close()


# Strict graph-board runs take minutes; the default pytest timeout is 60 s.
# Every test in this directory gets about twice the slowest measured test instead.
GRAPH_BOARD_TIMEOUT = 1800


def pytest_itemcollected(item):
    if not item.get_closest_marker('timeout'):
        item.add_marker(pytest.mark.timeout(GRAPH_BOARD_TIMEOUT, method='thread'))
