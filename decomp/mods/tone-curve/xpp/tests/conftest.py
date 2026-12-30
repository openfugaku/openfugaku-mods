"""The tone mods' X-T20 tests: strict graph-board runs take minutes (the default pytest
timeout is 60 s), and the board's fixture boots the three-mod card once per module."""

import pytest

from decomp.mods.tone_curve.xpp.tests.tone_board import camera, stock  # noqa: F401 - the module's fixtures (one card each)

GRAPH_BOARD_TIMEOUT = 2400


def pytest_itemcollected(item):
    if not item.get_closest_marker('timeout'):
        item.add_marker(pytest.mark.timeout(GRAPH_BOARD_TIMEOUT, method='thread'))
