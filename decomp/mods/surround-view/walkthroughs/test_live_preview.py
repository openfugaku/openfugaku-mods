"""Check native Fn readiness and the Surround View guide's starting state."""
from contextlib import nullcontext
from types import SimpleNamespace
from unittest.mock import Mock

import pytest

from tools.walkthroughs.__main__ import walkthroughs
from tools.walkthroughs.camera_test_support import camera_stub
from tools.walkthroughs.framing.outcomes import ASPECTS, native_code
from tools.walkthroughs.stock_settings import offset


@pytest.fixture(autouse=True)
def no_recording_idle_wait(monkeypatch):
    # The fakes model no virtual clock for the idle-REC wait.
    monkeypatch.setattr('tools.walkthroughs.framing.outcomes.wait_for_recording_idle', lambda *a, **k: None)


def test_display_timer_expires_before_fn_and_picker_opens_before_readback():
    selected = 0
    state = dict(active=0, timer=1)
    camera = camera_stub()
    camera.symbols = dict(menu_cursor=200, frame_policy=0x1000, x70_qfn_fn_view=400)
    camera.inventory = SimpleNamespace(menu=dict(cursor_active=0))
    # A retained cursor is insufficient while the native view is inactive.
    camera.menu = lambda: dict(pointer=400, selected_item=dict(value=selected), raw_items=[dict(value=selected)])
    timer_address = 0x1000 + 0xc5bc + 53*4
    camera.word = lambda address: state['active'] if address == 200 else state['timer']

    def press(key):
        assert key == 'fn'
        assert state['timer'] == 0, 'Fn is dropped while stock display timer 53 is active'
    camera.press = Mock(side_effect=press)
    camera._capture = Mock()

    def wait(predicate, description):
        assert not predicate()
        if description == 'stock Fn display timer gate':
            assert camera.word(timer_address) == 1
            camera.press.assert_not_called()
            state['timer'] = 0
        else:
            assert description == 'native function picker rows and cursor'
            camera.press.assert_called_once_with('fn')
            state['active'] = 1
        assert predicate()
    camera.wait_until = Mock(side_effect=wait)

    camera.open_function_picker(camera.symbols['x70_qfn_fn_view'])
    camera.press.assert_called_once_with('fn')
    assert camera.wait_until.call_count == 2
    camera._capture.assert_called_once_with(allow_selection_change=True)


def test_guide_reports_wrong_surround_in_initial_shooting_frame():
    guide = SimpleNamespace(step=lambda *args, **kwargs: nullcontext())
    camera = camera_stub()
    camera.symbols = dict(menu_cursor=200, ui_input_settings=1000)
    camera.inventory = SimpleNamespace(menu=dict(cursor_active=0))
    camera.board = object()
    camera.check = lambda state: state
    camera.session = SimpleNamespace(
        state_reader=lambda board: dict(ui=dict(mode=3, busy=False, pending=False)))
    aspect = ASPECTS[1].code
    camera.word = {
        200: 0,
        1000 + offset(camera, 'aspect'): native_code(aspect),
        'shape_aspect_ratio': aspect,
        'shape_desqueeze': 0,
        'shape_surround_view': 6,
    }.__getitem__
    hero = dict(walkthroughs(['surround-view'], target='x70-110'))[
        'surround-view/live_preview/surround_view'].function
    with pytest.raises(AssertionError, match='Expected BLACK surround, observed value 6'):
        hero(camera, guide)
