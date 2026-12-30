from contextlib import nullcontext
"""Popup traversal uses selectable rows while retaining disabled-row evidence."""
from types import SimpleNamespace
from unittest.mock import Mock

from . import menu_walk


def test_one_selectable_option_does_not_wait_for_an_impossible_focus_change(monkeypatch):
    parent = SimpleNamespace(popup_open=False)
    popup = SimpleNamespace(popup_open=True, popup_count=3, popup_focused=2, popup_current=2, popup_focused_label=SimpleNamespace(utf8=b'OFF'), tab=0)
    press = Mock(side_effect=[popup, parent])
    monkeypatch.setattr(menu_walk, '_press_focalized_ui', press)
    monkeypatch.setattr(menu_walk, '_snapshot_state', lambda page: dict(cursor=0, depth=1, title='PAGE', popup_open=page.popup_open))
    monkeypatch.setattr(menu_walk, '_row_record', lambda row: dict(value='ON', icon=False, icon_id=(0, 0, 0)))
    monkeypatch.setattr(menu_walk, '_popup_option', lambda page: 'ON')
    rows = [SimpleNamespace(label=SimpleNamespace(utf8=label.encode()),
        icon_role=0, label_role=0, value_icon_role=0, value_vector_role=0, opens=False, disabled=index < 2)
        for index, label in enumerate(('FACE ON', 'EYE AUTO', 'OFF'))]
    monkeypatch.setattr(menu_walk, '_app_row', lambda camera, index, **kwargs: rows[index])
    camera = SimpleNamespace(menu=lambda: dict(
        raw_items=[dict(index=i, value=i) for i in range(3)], item_statuses=[2, 2, 0]))
    report = dict(popups=[])
    menu_walk._inspect_choice(camera, object(), parent, report,
        SimpleNamespace(action_kind=0, opens=True, disabled=False), 'FACE DETECTION')
    assert [call.args[1] for call in press.call_args_list] == ['ok', 'back']
    evidence, = report['popups']
    assert evidence['option_count'] == 3 and evidence['selectable_option_steps'] == 1
    assert [row['disabled'] for row in evidence['visible_options']] == [True, True, False]


def test_settle_request_returns_the_snapshot_once_its_input_frame_is_presented(monkeypatch):
    before = SimpleNamespace(focus=0)
    after_input = SimpleNamespace(focus=1)
    counters = dict(requested=10, last_input=10, presented=10)
    monkeypatch.setattr(menu_walk, '_published_snapshot', Mock(return_value=before))
    monkeypatch.setattr(menu_walk, '_snapshot_state', lambda page: id(page))
    monkeypatch.setattr(menu_walk, '_app_snapshot', lambda camera: after_input)
    monkeypatch.setattr(menu_walk, '_session_counter_snapshot', lambda camera: dict(counters))
    def press(*args, **kwargs):
        counters.update(requested=11, last_input=11)
    camera = SimpleNamespace(focalized_ui_display=SimpleNamespace(owns_display=lambda board: True),
        board=object(), observe_input=lambda check: nullcontext(), press=press)
    def wait(predicate, *args, **kwargs):
        # The app publishes while it takes the input, before that frame is shown.
        assert not predicate()
        counters['presented'] = 11
        assert predicate()
    camera.wait_until = wait
    result = menu_walk._press_focalized_ui(camera, 'ok', 'popup', settle=True)
    assert result is after_input


def test_popup_traversal_reads_its_row_catalog_once_while_still_visiting_every_option(monkeypatch):
    labels = ('FIRST', 'DISABLED', 'LAST')
    def page(index):
        return SimpleNamespace(popup_open=True, popup_count=3, popup_focused=index,
            popup_current=0, popup_focused_label=SimpleNamespace(utf8=labels[index].encode()), tab=0)
    parent = SimpleNamespace(popup_open=False, tab=0, item_count=1, depth=1,
        title=SimpleNamespace(utf8=b'PAGE'))
    sequence = [page(0), page(2), page(0), parent]
    inputs = []
    def press(camera, key, description, **options):
        inputs.append(key)
        current = sequence.pop(0)
        assert options['predicate'](current)
        return current
    monkeypatch.setattr(menu_walk, '_press_focalized_ui', press)
    monkeypatch.setattr(menu_walk, '_snapshot_state', lambda page: dict(cursor=0, depth=1, title='PAGE', popup_open=page.popup_open))
    monkeypatch.setattr(menu_walk, '_row_record', lambda row: dict(value='FIRST', icon=False, icon_id=(0, 0, 0)))
    rows = [SimpleNamespace(label=SimpleNamespace(utf8=label.encode()), icon_role=0,
        label_role=0, value_icon_role=0, value_vector_role=0, opens=False, disabled=index == 1)
        for index, label in enumerate(labels)]
    read = Mock(side_effect=lambda camera, index, **options: rows[index])
    monkeypatch.setattr(menu_walk, '_app_row', read)
    camera = SimpleNamespace(menu=lambda: dict(raw_items=[dict(index=i) for i in range(3)],
                                              item_statuses=[0, 2, 0]))
    report = dict(popups=[])
    menu_walk._inspect_choice(camera, object(), parent, report,
        SimpleNamespace(action_kind=0, opens=True, disabled=False), 'CHOICE')
    assert inputs == ['ok', 'down', 'down', 'back']
    assert [call.args[1] for call in read.call_args_list] == [0, 1, 2]
    result, = report['popups']
    assert result['options_seen'] == ['FIRST', 'LAST'] and result['wrapped_to_start']


def test_a_repeated_option_list_is_compared_without_walking_it_again(monkeypatch):
    labels = ('FIRST', 'LAST')
    def page(index):
        return SimpleNamespace(popup_open=True, popup_count=2, popup_focused=index,
            popup_current=0, popup_focused_label=SimpleNamespace(utf8=labels[index].encode()), tab=0)
    parent = SimpleNamespace(popup_open=False, tab=0, item_count=1, depth=1,
        title=SimpleNamespace(utf8=b'PAGE'))
    sequence = [page(0), page(1), page(0), parent, page(1), parent]
    inputs = []
    def press(camera, key, description, **options):
        inputs.append(key)
        current = sequence.pop(0)
        assert options['predicate'](current)
        return current
    monkeypatch.setattr(menu_walk, '_press_focalized_ui', press)
    monkeypatch.setattr(menu_walk, '_snapshot_state', lambda page: dict(cursor=0, depth=1, title='PAGE', popup_open=page.popup_open))
    monkeypatch.setattr(menu_walk, '_row_record', lambda row: dict(value='FIRST', icon=False, icon_id=(0, 0, 0)))
    rows = [SimpleNamespace(label=SimpleNamespace(utf8=label.encode()), icon_role=0,
        label_role=0, value_icon_role=0, value_vector_role=0, opens=False, disabled=False) for label in labels]
    monkeypatch.setattr(menu_walk, '_app_row', lambda camera, index, **options: rows[index])
    camera = SimpleNamespace(menu=lambda: dict(raw_items=[dict(index=i) for i in range(2)],
                                              item_statuses=[0, 0]))
    report = dict(popups=[])
    for path in ('FIRST ROW', 'SECOND ROW'):
        menu_walk._inspect_choice(camera, object(), parent, report,
            SimpleNamespace(action_kind=0, opens=True, disabled=False), path)
    assert inputs == ['ok', 'down', 'down', 'back', 'ok', 'back']
    first, second = report['popups']
    assert not first['repeats_walked_options'] and second['repeats_walked_options']
    assert second['visible_options'] == first['visible_options']
