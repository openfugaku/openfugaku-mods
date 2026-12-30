"""The module-scoped `camera` fixture: one strict graph-board boot of the FILM EFFECTS X-T20 card
(clarity, color-chrome, the six still passes and effects-shuffle), at MF, in REC. The boot helper is
effects_board.py."""

import pytest

from decomp.mods.film_grain.xpp.tests.effects_board import available_reason, boot_camera


@pytest.fixture(scope='module')
def camera(tmp_path_factory):
    reason = available_reason()
    if reason is not None:
        pytest.skip(reason)
    cam = boot_camera(tmp_path_factory, 'xt20-film-effects')
    yield cam
    cam.board.close()


GRAPH_BOARD_TIMEOUT = 2700


def pytest_itemcollected(item):
    if 'graph' in item.name and not item.get_closest_marker('timeout'):
        item.add_marker(pytest.mark.timeout(GRAPH_BOARD_TIMEOUT, method='thread'))
