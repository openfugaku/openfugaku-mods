"""Live choices keep complete coverage without quadratic native row queries."""
from contextlib import contextmanager, nullcontext
from types import SimpleNamespace
from unittest.mock import Mock

import pytest

from . import live_picker, menu_walk, submenu_types


@pytest.mark.parametrize('count,initial', [(10, 0), (11, 5), (33, 0), (33, 17)])
def test_every_choice_is_applied_asserted_and_captured_without_row_queries(monkeypatch, count, initial):
    keys = [0, 3, 1] + list(range(10, 10 + count - 3))
    labels = [f'Choice {key}' for key in keys]
    focus = [initial]
    revision = [0]
    moving = [False]
    in_predicate = [False]
    inputs, captured, readbacks = [], [], []
    def page():
        return SimpleNamespace(popup_open=True, popup_count=count,
            popup_focused=focus[0], popup_current=focus[0],
            popup_focused_label=SimpleNamespace(utf8=labels[focus[0]].encode()))
    menu = dict(screen_kind='live_picker', setting_id=0x19a,
                raw_items=[dict(value=key) for key in keys], item_statuses=[0] * count)
    def wait_motion(predicate, description, *, track_frames):
        assert not track_frames
        assert predicate() == (not moving[0])
        moving[0] = False
        assert predicate()
    camera = SimpleNamespace(menu=lambda: menu, symbols={'FM_FocalHost_animationRunning': 1},
        catalog=SimpleNamespace(entry={'id': 'x70-110'}),
        word=lambda address: int(moving[0]), wait_until=wait_motion, _input=nullcontext)
    def turn(control, direction, *, result):
        assert control == 'command_control'
        inputs.append(direction)
        focus[0] += direction
        revision[0] += 1
        moving[0] = True
        assert 0 <= focus[0] < count  # bounded wheel, no implicit wraparound
        in_predicate[0] = True
        try:
            assert result()
        finally:
            in_predicate[0] = False
    camera.turn_control = turn
    def readback(camera, setting):
        assert setting == 0x19a
        readbacks.append(keys[focus[0]])
        return keys[focus[0]]
    @contextmanager
    def step(title, **kwargs):
        assert not moving[0]  # pixel settling begins only after wheel motion
        yield
        captured.append(focus[0])  # real Guide.step captures after assertions
    from . import hero
    query = Mock(side_effect=AssertionError('Native row mailbox is not navigation readiness'))
    monkeypatch.setattr(hero, '_app_row', query)
    def published(camera):
        assert not in_predicate[0], 'A turn predicate must not start another wait'
        return page()
    monkeypatch.setattr(live_picker, '_published_snapshot', published)
    monkeypatch.setattr(live_picker, '_app_snapshot', lambda camera: page())
    def fling(camera, previous, target):
        focus[0] = target
        revision[0] += 1
        moving[0] = True
        return page()
    monkeypatch.setattr(live_picker, '_fling_toward_edge', fling)
    monkeypatch.setattr(live_picker, '_session_counter_snapshot', lambda camera: dict(
        requested=revision[0], last_input=revision[0],
        laid_out=revision[0], presented=revision[0]))
    def published(camera, description, predicate, **kwargs):
        assert predicate(page())
        return page()
    monkeypatch.setattr(live_picker, '_wait_focalized_ui_page', published)
    monkeypatch.setattr(live_picker, '_setting_value', readback)
    artwork = Mock()
    monkeypatch.setattr(live_picker, 'assert_picker_artwork', artwork)
    result = live_picker.choose_every_option(camera, SimpleNamespace(step=step), expected_keys=keys)
    query.assert_not_called()
    assert len(captured) == count and set(captured) == set(range(count))
    assert readbacks == [keys[index] for index in captured]
    assert len(inputs) <= 2 * (count - 1) and set(inputs) <= {-1, 1}
    assert focus[0] == initial and result['initial'] == initial and result['keys'] == keys
    assert result['labels'] == labels
    assert artwork.call_count == count


@pytest.mark.parametrize('alpha,back,passes', [(186, True, True), (255, True, False),
                                             (186, False, False)])
def test_picker_artwork_rejects_opaque_focus_and_missing_back(alpha, back, passes):
    from PIL import Image, ImageDraw

    graphics = Image.new('RGBA', (720, 480))
    draw = ImageDraw.Draw(graphics)
    draw.rectangle((528, 217, 621, 262), fill=(70, 70, 72, alpha))
    if back:
        draw.line([(390, 230), (380, 240), (390, 250)], fill=(244, 244, 244, 227), width=3)
    if passes:
        assert live_picker.assert_picker_pixels(graphics)['focus_alpha'] == (186, 186)
    else:
        with pytest.raises(AssertionError):
            live_picker.assert_picker_pixels(graphics)


def test_choice_wait_rejects_an_old_picture_after_the_focus_metadata_changes(monkeypatch):
    focus = [0]
    revision = dict(requested=9, last_input=9,
                    laid_out=9, presented=9)
    def page():
        return SimpleNamespace(popup_open=True, popup_count=2,
                               popup_focused=focus[0], popup_current=focus[0])
    camera = SimpleNamespace(menu=lambda: dict(screen_kind='live_picker', item_statuses=[0, 0]),
        catalog=SimpleNamespace(entry={'id': 'x70-110'}),
                             _input=nullcontext)
    monkeypatch.setattr(live_picker, '_published_snapshot', lambda camera: page())
    monkeypatch.setattr(live_picker, '_app_snapshot', lambda camera: page())
    monkeypatch.setattr(live_picker, '_session_counter_snapshot', lambda camera: dict(revision))
    def turn(control, direction, **kwargs):
        assert control == 'command_control' and direction == 1
        focus[0] = 1
        revision['requested'] = 10
    camera.turn_control = turn
    def wait(camera, description, predicate, **kwargs):
        assert not predicate(page())  # new selection, old renderer/front buffer
        revision['last_input'] = 10
        assert not predicate(page())  # setter/preview returned, old renderer/front buffer
        revision['laid_out'] = 10
        assert not predicate(page())  # new render, old scanout
        revision['presented'] = 10
        revision['requested'] = 11  # later motion may already be preparing another frame
        assert predicate(page())
        return page()
    monkeypatch.setattr(live_picker, '_wait_focalized_ui_page', wait)
    assert live_picker.move_to(camera, 1).popup_current == 1


def test_a_missing_or_disabled_live_choice_still_fails(monkeypatch):
    camera = SimpleNamespace(menu=lambda: dict(screen_kind='live_picker',
        raw_items=[dict(value=0), dict(value=3)], item_statuses=[0, 2]))
    with pytest.raises(AssertionError):
        live_picker.choose_every_option(camera, object(), expected_keys=[0, 3])


def test_a_focused_choice_without_its_applied_value_still_fails(monkeypatch):
    menu = dict(screen_kind='live_picker', setting_id=0x19a,
                raw_items=[dict(value=0), dict(value=3)], item_statuses=[0, 0])
    camera = SimpleNamespace(menu=lambda: menu, symbols={'FM_FocalHost_animationRunning': 1},
        word=lambda address: 0,
        wait_until=lambda predicate, *args, **kwargs: predicate())
    monkeypatch.setattr(live_picker, '_published_snapshot', lambda camera:
        SimpleNamespace(popup_count=2, popup_current=0))
    monkeypatch.setattr(live_picker, 'move_to', lambda camera, target:
        SimpleNamespace(popup_focused=target, popup_current=target,
                        popup_focused_label=SimpleNamespace(utf8=b'VIVID')))
    monkeypatch.setattr(live_picker, '_setting_value', lambda camera, setting: 0)
    guide = SimpleNamespace(step=lambda *args, **kwargs: nullcontext())
    with pytest.raises(AssertionError):
        live_picker.choose_every_option(camera, guide, expected_keys=[0, 3])


def test_menu_walk_dispatches_by_live_screen_kind_instead_of_waiting_for_wrap(monkeypatch):
    parent = SimpleNamespace(popup_open=False)
    picker = SimpleNamespace(popup_open=True, popup_count=33, popup_current=32)
    open_choice = Mock(return_value=picker)
    monkeypatch.setattr(menu_walk, '_published_snapshot', lambda camera: picker)
    result = dict(keys=list(range(33)), labels=[str(index) for index in range(33)],
                  initial=0, setting=0x19a)
    exercise = Mock(return_value=result)
    leave = Mock(return_value=parent)
    monkeypatch.setattr(menu_walk, '_press_focalized_ui', open_choice)
    monkeypatch.setattr(menu_walk, '_snapshot_state', lambda page: dict(parent=1, popup_open=page.popup_open))
    monkeypatch.setattr(menu_walk, '_row_record', lambda row: dict(value='PROVIA'))
    monkeypatch.setattr(live_picker, 'choose_every_option', exercise)
    monkeypatch.setattr(submenu_types, '_press_picker_key', leave)
    from . import hero
    monkeypatch.setattr(hero, '_setting_value', lambda camera, setting: 0)
    camera = SimpleNamespace(menu=lambda: dict(screen_kind='live_picker'))
    report = dict(popups=[], pickers=[])
    row = SimpleNamespace(action_kind=0, opens=True, disabled=False)
    assert menu_walk._inspect_choice(camera, object(), parent, report, row, 'FILM SIMULATION') == 'live_picker'
    assert open_choice.call_args.args[1] == 'ok'
    # The walk applies the option after the current one, wrapping at the end.
    assert exercise.call_args.kwargs['indices'] == [0]
    assert leave.call_args.args[1] == 'back'
    assert report['popups'] == []
    evidence, = report['pickers']
    assert evidence['option_count'] == 33 and evidence['option_values'] == list(range(33))
    assert evidence['restored_initial'] and evidence['value_unchanged']


def test_long_return_uses_native_flick_input_and_waits_for_its_applied_frame(monkeypatch):
    from tools.walkthroughs import touch
    inputs = []
    revision = [7]
    for name in ('touch_down', 'touch_move', 'touch_up', 'touch_wait'):
        def event(camera, value, name=name):
            inputs.append((name, value))
            if name == 'touch_up':
                revision[0] = 8
        monkeypatch.setattr(touch, name, event)
    camera = SimpleNamespace(menu=lambda: dict(raw_items=[{}] * 33),
        symbols=dict(FM_FocalHost_animationRunning=1), word=lambda address: 0)
    old = SimpleNamespace(popup_focused=32, popup_option_pitch=46)
    current = SimpleNamespace(popup_open=True, popup_focused=0, popup_current=0)
    monkeypatch.setattr(live_picker, '_session_counter_snapshot', lambda camera: dict(
        last_input=revision[0], presented=revision[0]))
    def wait(camera, description, predicate, **options):
        assert predicate(current)
        assert options['session_before']['last_input'] == 7
        return current
    monkeypatch.setattr(live_picker, '_wait_focalized_ui_page', wait)
    assert live_picker._fling_toward_edge(camera, old, 0) is current
    assert [name for name, _ in inputs] == ['touch_down', 'touch_wait', 'touch_move', 'touch_wait',
        'touch_move', 'touch_wait', 'touch_move', 'touch_wait', 'touch_up']
    assert inputs[0][1] == (719, 80)
    assert inputs[-1][1] == (719, 440)


def test_shift_wait_rejects_the_picker_frame_after_the_grid_model_opens(monkeypatch):
    from . import submenu_types

    counters = dict(last_input=6, presented=6)
    page = SimpleNamespace(editor_open=True)
    camera = SimpleNamespace(press=Mock())
    from . import hero
    monkeypatch.setattr(hero, '_session_counter_snapshot', lambda camera: dict(counters))
    from tools.walkthroughs import focalized_ui_session
    monkeypatch.setattr(focalized_ui_session, 'session_counter_snapshot',
                        lambda camera: dict(counters))
    def wait(camera, description, predicate, **kwargs):
        assert not predicate(page)  # grid model published, picker still on screen
        counters['last_input'] = 7
        assert not predicate(page)  # command complete, picker still on screen
        counters['presented'] = 7
        assert predicate(page)
        return page
    monkeypatch.setattr(hero, '_wait_focalized_ui_page', wait)
    assert submenu_types._shift_input(camera, 'right', 'presented shift grid',
        lambda current: current.editor_open) is page
    camera.press.assert_called_once_with('right', navigation=True, capture=False)


def test_priority_variants_surround_auto_and_leave_every_resident_key_intact():
    camera = SimpleNamespace(symbols={})
    stock = live_picker.wb_keys(camera)
    camera.symbols['FM_Development_awbPriority'] = 1
    choices = live_picker.wb_keys(camera)
    assert choices == [0x10001, 0, 0x10002, *stock[1:]]
    assert [live_picker.stock_key(key) for key in choices] == [0, 0, *stock]
