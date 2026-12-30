"""Setting stores can precede the bound action's indicator publication."""
from types import SimpleNamespace
from unittest.mock import Mock

import pytest

from decomp.mods.controls.walkthroughs.controls import _indicated
from tools.walkthroughs.camera_test_support import camera_stub, watchable_board


@pytest.mark.parametrize('publishes', [False, True])
def test_change_indicator_waits_for_publication_after_the_setting_changes(publishes):
    camera = camera_stub()
    shown = [0]
    watchable_board(camera, after_run=lambda: shown.__setitem__(0, int(publishes)))
    camera.symbols = dict(bindings_indicator_shown=4)
    camera.word = lambda address: shown[0]
    camera.guide = None
    camera.session = SimpleNamespace(execution_error=None)
    camera._sample_recording = Mock()
    if publishes:
        _indicated(camera, 0)
        assert shown[0] == 1
        camera.board.run.assert_called_once()
    else:
        with pytest.raises(TimeoutError, match='Change indicator not shown'):
            _indicated(camera, 0)
        assert camera.board.virtual_ticks == 12_000_000


def test_focal_presentation_counts_as_the_change_indicator():
    camera = camera_stub()
    presented = [3]
    watchable_board(camera, after_run=lambda: presented.__setitem__(0, 4))
    camera.symbols = dict(bindings_indicator_shown=4, Focalized_observedSettingChanges=8)
    camera.word = lambda address: presented[0] if address == 8 else 0
    camera.guide = None
    camera.session = SimpleNamespace(execution_error=None)
    camera._sample_recording = Mock()
    _indicated(camera, 3)
    assert presented[0] == 4
