"""Movie validation accepts a static subject and still checks the selected look."""
import json
from types import SimpleNamespace
from unittest.mock import Mock, patch

import numpy as np
import pytest

from tools.walkthroughs.__main__ import walkthroughs


def helper():
    guide = dict(walkthroughs(['f-log'], target='x70-110'))['f-log/recording/recording']
    return guide.function.__globals__['_movie_scene']


def camera(film):
    image = dict(pixels=dict(sensor=dict(film=film)))
    native = SimpleNamespace(device_state_values=lambda kind: json.dumps([dict(images=image)]))
    return SimpleNamespace(board=SimpleNamespace(native=native,
        complete_state_json=lambda: dict(resources=dict(images=dict(live_image=image)))),
        wait_until=Mock())


def test_identical_current_movie_raster_does_not_require_another_content_change():
    current = np.arange(48*32*3).reshape(32, 48, 3).astype(float)
    owner = camera([1, 2])
    owner.wait_until.side_effect = lambda ready, description: assert_ready(ready)
    check = helper()
    display = SimpleNamespace(png=lambda: b'current')
    with patch.dict(check.__globals__, _current_recording_thumbnail=lambda _: current,
                    capture_display=lambda *args, **kwargs: display,
                    scene=lambda _: (current, {})):
        np.testing.assert_array_equal(check(owner, [1, 2], None), current)


def assert_ready(ready):
    assert ready()


@pytest.mark.parametrize('blank,unchanged', [(True, False), (False, True)])
def test_blank_movie_and_unchanged_on_look_keep_waiting(blank, unchanged):
    current = np.zeros((32, 48, 3)) if blank else np.arange(48*32*3).reshape(32, 48, 3)
    owner = camera([1, 2])
    def wait(ready, description):
        assert not ready()
        raise TimeoutError(description)
    owner.wait_until.side_effect = wait
    check = helper()
    with patch.dict(check.__globals__, _current_recording_thumbnail=lambda _: current,
                    capture_display=lambda *args, **kwargs: SimpleNamespace(png=lambda: b'current'),
                    scene=lambda _: (current, {})):
        with pytest.raises(TimeoutError, match='visible movie scene'):
            check(owner, [1, 2], current if unchanged else None)


def test_wrong_processing_bank_fails_even_for_the_first_movie_view():
    current = np.arange(48*32*3).reshape(32, 48, 3)
    owner = camera([9])
    def wait(ready, description):
        assert not ready()
        raise TimeoutError(description)
    owner.wait_until.side_effect = wait
    check = helper()
    with patch.dict(check.__globals__, _current_recording_thumbnail=lambda _: current,
                    capture_display=lambda *args, **kwargs: SimpleNamespace(png=lambda: b'current'),
                    scene=lambda _: (current, {})):
        with pytest.raises(TimeoutError, match='visible movie scene'):
            check(owner, [1, 2], None)


def test_visible_old_frame_waits_for_the_selected_sensor_bank():
    current = np.arange(48*32*3).reshape(32, 48, 3)
    owner = camera([1, 2])
    owner.board.native.device_state_values = Mock(side_effect=[
        json.dumps([dict(images=dict(pixels=dict(sensor=dict(film=film))))])
        for film in ([9], [9], [1, 2])])
    def wait(ready, description):
        assert [ready(), ready(), ready()] == [False, False, True]
    owner.wait_until.side_effect = wait
    check = helper()
    with patch.dict(check.__globals__, _current_recording_thumbnail=lambda _: current,
                    capture_display=lambda *args, **kwargs: SimpleNamespace(png=lambda: b'current'),
                    scene=lambda _: (current, {})):
        check(owner, [1, 2], None)
