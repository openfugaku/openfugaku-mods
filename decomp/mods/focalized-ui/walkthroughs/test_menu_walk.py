"""Walkthrough guards reject the three observed camera regressions."""
import ctypes
from contextlib import nullcontext, contextmanager
from types import SimpleNamespace
from unittest.mock import patch

import pytest
from tools.focalized_ui.model import MenuModel, Row, FOCUS_SCOPE_ROWS
from . import menu_walk


def test_settled_navigation_waits_for_its_gpu_presentation():
    old = SimpleNamespace(focused=0)
    current = SimpleNamespace(focused=0)
    counters = dict(requested=10, last_input=10, presented=10)
    def press(*args, **kwargs):
        current.focused = 1
        counters.update(requested=11, last_input=11)
    def wait(ready, *args, **kwargs):
        assert not ready(), 'Published model is ahead of the displayed frame'
        counters['presented'] = 11
        counters['requested'] = 12  # A later animation frame is still pending.
        assert ready()
    camera = SimpleNamespace(board=object(), focalized_ui_display=SimpleNamespace(
        owns_display=lambda board: True), symbols={'FM_FocalHost_animationRunning': 1},
        observe_input=lambda check: nullcontext(),
        word=lambda address: 0, press=press, wait_until=wait)
    with patch.object(menu_walk, '_published_snapshot', return_value=old), \
         patch.object(menu_walk, '_app_snapshot', return_value=current), \
         patch.object(menu_walk, '_snapshot_state', side_effect=lambda page: page.focused), \
         patch.object(menu_walk, '_session_counter_snapshot', side_effect=lambda camera: dict(counters)):
        result = menu_walk._press_focalized_ui(camera, 'down', 'Presented next row', settle=True)
    assert result.focused == 1


def test_tab_navigation_reports_a_stuck_selection_instead_of_looping():
    from . import hero
    from tools.focalized_ui.model import AppSnapshot, FOCUS_SCOPE_TABS
    page = AppSnapshot(tab=0, tab_count=3, focus=FOCUS_SCOPE_TABS)
    page.title.utf8 = b'PLAYBACK MENU'

    def press(camera, key, description):
        page.focus = FOCUS_SCOPE_TABS if key == 'left' else FOCUS_SCOPE_ROWS
        return page

    with patch.object(hero, '_published_snapshot', return_value=page), \
         patch.object(hero, '_press_focalized_ui', side_effect=press) as navigation:
        with pytest.raises(AssertionError, match='did not reach tab 2'):
            hero._move_to_tab(object(), 'PLAYBACK MENU', 2)
    assert navigation.call_count <= 4 * page.tab_count


def test_exposure_section_uses_the_stock_program_caption(monkeypatch):
    size, exposure, mode = Row(), Row(), Row()
    size.label.utf8 = b'IMAGE SIZE'
    exposure.label.utf8 = b'EXPOSURE'
    mode.label.utf8 = b'SCENE POSITION'
    mode.disabled = True
    camera = SimpleNamespace(word=lambda key: {'ov48_ui':100, 'ov48_parameters':200,
        100:33, 200+0xe33c:0}[key], symbols={'MenuOrder_aeAfPageStatus': 0x1000},
        _menu_references=lambda: SimpleNamespace(resources=SimpleNamespace(
            text=lambda resource: ('PROGRAM AE', ()))))
    monkeypatch.setattr(menu_walk, '_published_snapshot', lambda camera: object())
    monkeypatch.setattr(menu_walk, '_screen_rows', lambda camera, page: (size, exposure, mode))

    with pytest.raises(AssertionError, match='Stock exposure heading'):
        menu_walk._assert_shooting_heading(camera)
    mode.label.utf8 = b'PROGRAM AE'
    assert menu_walk._assert_shooting_heading(camera)['resource'] == 0x128
    mode.disabled = False
    with pytest.raises(AssertionError, match='Stock exposure heading'):
        menu_walk._assert_shooting_heading(camera)


def test_bottom_section_requires_the_actual_rail_to_show_page_five():
    model = MenuModel(tab_count=8)
    tabs = model.tabs
    for index in range(5):
        tabs[index].node=0xa000
        tabs[index].first_row=index*7
        tabs[index].row_count=6 if index == 4 else 7
    for index in range(5,8):
        tabs[index].node=0xb000
        tabs[index].row_count=1
    page = SimpleNamespace(depth=1, focus=FOCUS_SCOPE_ROWS, focused_item=0,
        focused=0, first_visible=25, visible_count=9, item_count=34, tab=3)
    def wait_until(ready, *args, **kwargs):
        assert ready()
    camera = SimpleNamespace(board=object(), wait_until=wait_until,
        focalized_ui_menu=SimpleNamespace(rail_tabs=lambda board: tabs))
    with pytest.raises(AssertionError, match='Rail does not follow list position'):
        menu_walk._assert_section(camera,page)
    page.tab=4
    menu_walk._assert_section(camera,page)


def test_root_navigation_rejects_an_intermediate_stock_display():
    owned = [True]
    probe = [None]
    @contextmanager
    def observe(callback):
        probe[0]=callback
        yield
    def press(*args,**kwargs):
        owned[0]=False
        probe[0]()
    camera=SimpleNamespace(board=object(), focalized_ui_display=SimpleNamespace(
        owns_display=lambda board: owned[0]), symbols={'menu_cursor': 0},
        inventory=SimpleNamespace(menu={'cursor_active': 0x1368}), word=lambda address: 1,
        observe_input=observe, press=press)
    with patch.object(menu_walk,'_published_snapshot',return_value=object()), \
         patch.object(menu_walk,'_snapshot_state',return_value={}):
        with pytest.raises(AssertionError,match='exposed a stock frame'):
            menu_walk._press_focalized_ui(camera,'right','Root switch')


def test_visiting_rows_does_not_requery_the_entire_catalog_after_every_key(monkeypatch):
    from unittest.mock import Mock
    from . import hero
    pages = [SimpleNamespace(title=SimpleNamespace(utf8=b'SHOOTING MENU'), tab=0,
        focus=FOCUS_SCOPE_ROWS, focused=index, item_count=2, popup_open=False) for index in (0, 1)]
    rows = [Row(), Row()]
    for index, row in enumerate(rows):
        row.label.utf8 = f'Editor {index}'.encode()
        row.action_kind = 2
    read = Mock(side_effect=lambda camera, index: rows[index])
    monkeypatch.setattr(hero, '_app_row', read)
    monkeypatch.setattr(menu_walk, '_app_row', read)
    monkeypatch.setattr(menu_walk, '_published_snapshot', Mock(side_effect=pages))
    monkeypatch.setattr(menu_walk, '_snapshot_state', lambda page: dict(focused=page.focused))
    press = Mock(side_effect=[pages[1], pages[0]])
    monkeypatch.setattr(menu_walk, '_press_focalized_ui', press)
    monkeypatch.setattr(menu_walk, '_highlight_drift', lambda camera: None)
    report = dict(tab_index=0, rows=[], visited_rows=[])
    # The screen's drawing counters: no clipped label, no blank-layer overflow.
    counters = {'Focal_unfitLabelsLastBuild': 0, 'FM_FocalRenderer_blankLayerOverflows': 0}
    camera = SimpleNamespace(word=lambda name: counters[name],
                             symbols={'Focal_unfitLabelsLastBuild': 0x1000})
    menu_walk._scan_screen(camera, object(), report, pages[0], level=0)
    assert len(report['visited_rows']) == 2
    assert [call.args[1] for call in read.call_args_list] == [0, 1, 0, 1]
    assert [call.args[1] for call in press.call_args_list] == ['down', 'down']


def _page_row(label, icon_id=(0, 0, 0)):
    return dict(label=label, value='', disabled=False, opens=False, action_kind=0,
                icon=any(icon_id), icon_id=icon_id)


def test_rows_sharing_a_label_are_told_apart_by_their_icon():
    slots = [_page_row('CREATE NEW', (0, 0xf300 + slot, 0)) for slot in range(7)]
    assert menu_walk._page_row_problems(slots) == {}
    assert menu_walk._page_row_problems(slots + [slots[0]]) == {'duplicate': ['CREATE NEW']}


def test_one_iconless_row_among_icon_rows_is_reported():
    rows = [_page_row('ISO', (0, 0xf010, 0)), _page_row('PROGRAM AE')]
    assert menu_walk._page_row_problems(rows) == {'icon': ['ISO'], 'iconless': ['PROGRAM AE']}
