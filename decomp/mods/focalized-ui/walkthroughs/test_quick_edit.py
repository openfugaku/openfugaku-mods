"""Every live assignment is saved with one final capture per native transaction."""
from contextlib import contextmanager
from types import SimpleNamespace

from . import hero, submenu_types


def test_complete_catalog_and_all_slots_are_saved_without_capturing_intermediate_scrolls(monkeypatch):
    keys = list(range(28)) + [0x10001, 0x10002]
    state = dict(popup=False, focus=0, slot=0, values=[0]*16, depth=0, captures=0, editor=False)
    selected, committed, returns = [], [], []
    def saved():
        return state['values'][state['slot']]
    def text(value):
        return SimpleNamespace(utf8=f'FUNCTION {value}'.encode())
    def snapshot():
        return SimpleNamespace(popup_open=state['popup'], focused=state['slot'], item_count=16,
            popup_count=len(keys), popup_focused=state['focus'], popup_current=keys.index(saved()),
            title=text(saved()), focused_label=text(saved()),
            popup_focused_label=text(keys[state['focus']]))
    monkeypatch.setattr(hero, '_published_snapshot', lambda camera: snapshot())
    def wait(camera, description, predicate, **options):
        result = snapshot()
        assert predicate(result)
        return result
    monkeypatch.setattr(hero, '_wait_focalized_ui_page', wait)
    def intrusive_query(*args):
        raise AssertionError('Assignments are already published; no scanner call is needed')
    monkeypatch.setattr(hero, '_setting_value', intrusive_query)
    def row(camera, index, *, option=False):
        assert not option, 'Focused labels are already in the publication'
        return SimpleNamespace(label=text(saved()))
    monkeypatch.setattr(hero, '_app_row', row)
    @contextmanager
    def transaction():
        state['depth'] += 1
        try:
            yield
        finally:
            state['depth'] -= 1
        if not state['depth']:
            state['captures'] += 1
    @contextmanager
    def step(*args, **kwargs):
        yield
    def select(reference):
        if reference.menu == 0x69:
            assert not state['popup']
            return
        assert state['depth'] and state['popup']
        assert reference.menu == 0x6a + state['slot']
        selected.append((state['slot'], reference.key))
        state['focus'] = keys.index(reference.key)
    def press(key, *, capture=True, navigation=False):
        if key == 'right':
            state['slot'] += 1
        elif key == 'up':
            state['slot'] -= 4
        elif key == 'ok':
            assert not capture
            if state['popup']:
                state['values'][state['slot']] = keys[state['focus']]
                committed.append((state['slot'], saved()))
            else:
                state['focus'] = keys.index(saved())
            state['popup'] = not state['popup']
        elif key == 'down':
            if state['popup']:
                state['focus'] = (state['focus']+1) % len(keys)
            else:
                state['slot'] += 4
        elif key == 'back':
            if not state['popup']:
                # The page remains published until BACK's slide finishes.
                state['closing'] = True
            state['popup'] = False
    def press_and_wait(key, predicate, description):
        press(key, capture=False)
        if key == 'back':
            assert state.pop('closing') and state['editor']
            assert not predicate(), 'BACK initially retains the outgoing grid'
            state['editor'] = False
            returns.append(description)
        assert predicate()
    camera = SimpleNamespace(open_menu_item=lambda reference: state.update(editor=True, slot=0), press=press, press_and_wait=press_and_wait,
        select_menu_item=select, _focalized_ui_navigation=transaction, board=object(),
        focalized_ui_menu=SimpleNamespace(open=lambda board: True,
            observed=lambda board: SimpleNamespace(applied_count=len(committed),
                applied_key=committed[-1][1] if committed else None)),
        menu=lambda: dict(menu_id=0x69 if state['editor'] else 0x7a, setting_id=0x10001,
            pointer=300 if state['editor'] else 200,
            screen_kind='popup' if state['popup'] else 'grid', cursor=state['slot'],
            selected_item=dict(value=state['slot'] if state['editor'] else 4, current_value=saved()),
            raw_items=[dict(value=key) for key in keys], item_statuses=[0] * len(keys)))
    for scenario in (submenu_types.quick_edit, submenu_types.quick_edit_functions,
                     submenu_types.quick_edit_remaining):
        scenario(camera, SimpleNamespace(step=step))
    middle = len(keys) // 2
    expected = ([(slot, 1) for slot in range(16)] +
                [(0, key) for key in keys[2:middle] + keys[:2] + keys[middle:]])
    assert len(returns) == 3
    assert selected == committed == expected
    assert state['values'] == [keys[-1]] + [1]*15
    assert state['captures'] == len(expected) + 6  # entry and cancellation in each segment


def test_checkpointed_guides_cover_all_slots_and_both_catalog_halves(monkeypatch):
    parts = []
    monkeypatch.setattr(submenu_types, '_quick_edit', lambda camera, guide, part: parts.append(part))
    for scenario in (submenu_types.quick_edit, submenu_types.quick_edit_functions,
                     submenu_types.quick_edit_remaining):
        scenario(None, None)
    assert parts == ['slots', 0, 1]
    assert submenu_types.quick_edit_functions.walkthrough_start_from is submenu_types.quick_edit
    assert submenu_types.quick_edit_remaining.walkthrough_start_from is submenu_types.quick_edit_functions
