"""The module-scoped `camera` fixture: one strict graph-board boot of the COLOR CHROME + CLARITY
X-T20 SD card (decomp/mods/color-chrome, decomp/mods/clarity), at MF,
in REC. The boot helper is chrome_board.py (named apart from clarity's board.py: both folders are on sys.path in one pytest run)."""

import pytest

from decomp.mods.color_chrome.xpp.tests.chrome_board import available_reason, boot_camera


@pytest.fixture(scope='module')
def camera(tmp_path_factory):
    reason = available_reason()
    if reason is not None:
        pytest.skip(reason)
    cam = boot_camera(tmp_path_factory, 'xt20-color-chrome')
    yield cam
    cam.board.close()


GRAPH_BOARD_TIMEOUT = 1800


def pytest_itemcollected(item):
    if 'graph' in item.name and not item.get_closest_marker('timeout'):
        item.add_marker(pytest.mark.timeout(GRAPH_BOARD_TIMEOUT, method='thread'))
