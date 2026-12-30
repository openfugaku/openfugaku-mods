"""Settings shared by the X-T20 date-folders tests."""

import pytest


# Strict graph-board runs take minutes; the default pytest timeout is 60 s.
# Every test in this directory gets about twice the slowest measured test instead.
GRAPH_BOARD_TIMEOUT = 1800


def pytest_itemcollected(item):
    if not item.get_closest_marker('timeout'):
        item.add_marker(pytest.mark.timeout(GRAPH_BOARD_TIMEOUT, method='thread'))
