"""A guided tour of Focalized UI menus, choices, tabs and the value editor."""

import ctypes

from fujimod.walkthroughs import option, ref, walkthrough
from tools.walkthroughs.applicability import needs_capability, needs_linked
from tools.walkthroughs.heroes import observe_options, scenario
from tools.walkthroughs.menu_style import ITEM as MENU_STYLE, choices, choose, reopen
from tools.walkthroughs.touch import (
    touch_down, touch_drag, touch_move, touch_up, touch_wait,
)
from tools.walkthroughs.focalized_ui_session import (
    counter_delta as _counter_delta,
    input_presented as _input_presented,
    session_counter_snapshot as _session_counter_snapshot,
)
from tools.focalized_ui.model import AppSnapshot, FOCUS_SCOPE_ROWS, FOCUS_SCOPE_TABS, Text

# The sectioned menu: the Focalized session (session.c) opens a SHOOTING MENU root that lists
# the shooting sections, beside the SET-UP tabs. An XPP body links no session: its page keeps
# the body's stock tabs (xpp_menu.py), so guides of the sectioned menu are not offered there.
SECTIONED_MENU = 'Focalized_sessionPhase'
sectioned_menu = needs_linked(SECTIONED_MENU)
# This module's guides show the sectioned menu.
WALKTHROUGH_NEEDS_LINKED = (SECTIONED_MENU,)

SHOOTING = ref(menu='ui_shooting_menu_node')
SETUP = ref(menu='ui_setup_menu_node')
SOUND_FLASH = ref(menu='ui_setup_menu_node', key=0x44)
TIME_DIFFERENCE_ENTRY = ref(menu='ui_setup_menu_node', key=0x98)
TIME_DIFFERENCE_EDITOR = ref(
    menu=73,
    key=0x1,
    via=TIME_DIFFERENCE_ENTRY,
)
IMAGE_QUALITY = ref(menu='ui_shooting_menu_node', key=0x3d)
FILM_SIMULATION = ref(menu='ui_shooting_menu_node', key=0x16)

SOUND_FLASH_VALUES = (1, 0)
# IMAGE QUALITY's option keys; jpeg-max adds ULTRAFINE (6) and ULTRAFINE+RAW (7).
IMAGE_QUALITY_VALUES = {'FINE': 0, 'NORMAL': 1, 'FINE+RAW': 2, 'NORMAL+RAW': 3, 'RAW': 4,
                        'ULTRAFINE': 6, 'ULTRAFINE+RAW': 7}
SETUP_TAB = 5


def _page_text(value):
    raw = bytes(value).split(b'\0', 1)[0]
    return raw.decode('utf-8')


def _app_snapshot(camera):
    """The menu app's published snapshot, or None while the guest is mid-write."""
    return camera.focalized_ui_menu.snapshot(camera.board, any_phase=True)


def _published_snapshot(camera):
    """The menu app's snapshot, once the guest has finished writing it."""
    found = {}

    def ready():
        snapshot = _app_snapshot(camera)
        if snapshot is None:
            return False
        found['snapshot'] = snapshot
        return True

    camera.wait_until(ready, 'the Focalized UI menu app snapshot to settle',
                      seconds=15, track_frames=False)
    return found['snapshot']


def _app_row(camera, index, *, option=False):
    """Row `index` of the open screen, or popup option `index`, as its cell draws it."""
    from tools.focalized_ui.row_query import app_row

    row = app_row(camera.board, camera.symbols, index, option=option)
    assert row is not None, (index, option)
    return row


def _screen_rows(camera, page):
    return [_app_row(camera, index) for index in range(page.item_count)]


def _snapshot_record(snapshot):
    """Every snapshot field as plain values, for reports."""
    record = {}
    for name, kind in AppSnapshot._fields_:
        value = getattr(snapshot, name)
        record[name] = (_page_text(value.utf8) if kind is Text else
                        float(value) if kind is ctypes.c_float else int(value))
    return record


def _snapshot_state(snapshot):
    """Menu state, excluding publication sequence and transient scroll geometry."""
    record = _snapshot_record(snapshot)
    for name in ('sequence', 'rows_scroll_offset', 'rows_indicator_top',
                 'rows_indicator_height', 'popup_scroll_offset'):
        del record[name]
    return record


def _more_above(page):
    return page.first_visible > 0


def _more_below(page):
    return page.first_visible + page.visible_count < page.item_count


def _scroll_handle_center_y(page):
    """The scroll handle's center from the app's published layout."""
    return round(page.rows_indicator_top + page.rows_indicator_height / 2)


def _page_title(page):
    return _page_text(page.title.utf8)


def _selected_row(page):
    assert 0 <= page.focused < page.item_count, (page.focused, page.item_count)
    return _page_text(page.focused_label.utf8)


def _wait_touch_page(camera, description, predicate, *, settled=True):
    """A settled page is the one the touch's own frame showed: the app
    publishes its snapshot while it takes the touch, before the host has
    recorded that input or laid it out."""
    session_before = _session_counter_snapshot(camera)
    return _wait_focalized_ui_page(
        camera,
        description,
        lambda page: predicate(page) and (
            not settled or (_input_presented(camera, session_before)
                            and not camera.word(camera.symbols['FM_FocalHost_animationRunning']))
        ),
        session_before=session_before,
    )


def _session_timeout_report(camera, before):
    after = _session_counter_snapshot(camera)
    changes = []
    for label, name in (
        ('input_overflow', 'FM_FocalHost_inputOverflowCount'),
        ('requested_frame', 'requested'),
        ('last_applied_input', 'last_input'),
        ('laid_out_frame', 'laid_out'),
        ('presented_frame', 'presented'),
    ):
        value = _counter_delta(before[name], after[name])
        changes.append(f'{label}={before[name]}->{after[name]} '
                       f'(delta {value})')
    frames = _counter_delta(before['displayed_frames'], after['displayed_frames'])
    changes.append(f'displayed_frames={before["displayed_frames"]}'
                   f'->{after["displayed_frames"]} (delta {frames})')
    try:
        page = _app_snapshot(camera)
        if page is None:
            changes.append('app_snapshot=mid-write or absent')
        else:
            changes.append(
                f'app_snapshot={_page_title(page)!r}, focused={page.focused}, '
                f'focused_label={_selected_row(page) if page.item_count else None!r}, '
                f'tab={page.tab}/{page.tab_count}, focus={page.focus}, '
                f'items={page.item_count}, first_visible={page.first_visible}, '
                f'visible={page.visible_count}, popup_open={page.popup_open}, '
                f'FM_FocalHost_animationRunning={camera.word(camera.symbols["FM_FocalHost_animationRunning"])}'
            )
    except Exception as error:
        changes.append(f'app_snapshot_unavailable={type(error).__name__}: {error}')
    return 'Focalized UI session counters: ' + ', '.join(changes)


def _wait_focalized_ui_page(camera, description, predicate, *, session_before=None, settle=False):
    display = camera.focalized_ui_display
    found = {}

    def ready():
        if not display.owns_display(camera.board) or not camera.focalized_ui_menu.open(camera.board):
            return False
        page = _app_snapshot(camera)
        if page is None:
            return False
        try:
            _page_title(page)
            if not predicate(page):
                return False
        except UnicodeDecodeError:
            return False
        found['page'] = page
        return True

    try:
        camera.wait_until(
            ready,
            description,
            seconds=15,
            track_frames=False,
        )
    except TimeoutError as error:
        if session_before is None:
            raise
        try:
            counters = _session_timeout_report(camera, session_before)
        except Exception as diagnostic_error:
            counters = ('Focalized UI session counters unavailable: '
                        f'{type(diagnostic_error).__name__}: {diagnostic_error}')
        raise TimeoutError(f'{error}; {counters}') from error
    if settle:
        camera._capture(allow_selection_change=True)
        return _published_snapshot(camera)
    return found['page']


def _continuous_gl(camera):
    """Every input acknowledgment of GL navigation: no stock menu frame is
    on the display, not even a transient one."""
    from tools.walkthroughs.menu_frames import stock_menu_frame
    def check():
        assert not stock_menu_frame(camera), 'Menu navigation exposed a stock frame'
    return check


def _press_focalized_ui(camera, key, description, *, predicate=None, settle=False):
    display = camera.focalized_ui_display
    if not display.owns_display(camera.board):
        raise AssertionError(f'Focalized UI does not own the display before {key}')
    previous_page = _published_snapshot(camera)
    previous_state = _snapshot_state(previous_page)
    session_before = _session_counter_snapshot(camera)
    with camera.observe_input(_continuous_gl(camera)):
        camera.press(key, navigation=True, capture=False)
    return _wait_focalized_ui_page(
        camera,
        description,
        lambda page: (_snapshot_state(page) != previous_state
                      and (predicate is None or predicate(page))
                      and (not settle or not camera.word(
                          camera.symbols['FM_FocalHost_animationRunning']))),
        session_before=session_before, settle=settle,
    )


def _enter_focalized_ui_tab(camera, tab, title):
    page = _published_snapshot(camera)
    if page.focus != FOCUS_SCOPE_TABS:
        page = _press_focalized_ui(camera, 'left', f'{title} tab rail frame')
        assert page.focus == FOCUS_SCOPE_TABS, page.focus
    session_before = _session_counter_snapshot(camera)
    camera.press('right', navigation=True, capture=False)
    page = _wait_focalized_ui_page(
        camera,
        f'the {title} tab frame',
        lambda current: _page_title(current) == title,
        session_before=session_before,
    )
    assert page.tab == tab, (page.tab, tab)
    return page


def _move_to_row(camera, title, label, *, row_key=None):
    # Rows stay in the same order while moving the selection. Query the target
    # once: each row query schedules a guest UI task and advances execution.
    target = None
    visited = set()
    for _ in range(64):
        page = _published_snapshot(camera)
        assert _page_title(page) == title, _page_title(page)
        if _selected_row(page) == label:
            return page
        selected = _selected_row(page)
        state = (page.tab, page.focused, selected, page.focus, page.popup_open)
        if state in visited:
            break
        visited.add(state)
        if target is None:
            if row_key is None:
                target = next((index for index in range(page.item_count)
                               if _page_text(_app_row(camera, index).label.utf8) == label), -1)
            else:
                menu = camera.menu()
                matches = [row['listed_index'] for row, status in
                           zip(menu['raw_items'], menu['item_statuses'], strict=True)
                           if row['value'] == row_key and status == 0]
                assert len(matches) == 1, (label, row_key, matches)
                target, = matches
        direction = 'up' if 0 <= target < page.focused else 'down'
        page = _press_focalized_ui(
            camera, direction, f'{title} frame while finding {label}',
            predicate=lambda current: _page_title(current) == title
                and not current.popup_open
                and 0 <= current.focused < current.item_count
                and _selected_row(current) != selected)
    page = _published_snapshot(camera)
    raise AssertionError(
        f'Native DOWN did not select {label}: '
        f'{_page_title(page)} / {_selected_row(page)}')


def _focus_stock_row(camera, title, label, reference):
    page = _move_to_row(camera, title, label, row_key=reference.key)
    row = camera.menu()['selected_item']
    assert row['value'] == reference.key and row['child_pointer'], (label, row)
    return page


def _move_to_tab(camera, title, target):
    page = _published_snapshot(camera)
    assert _page_title(page) == title, page
    assert page.focus == FOCUS_SCOPE_TABS, 'LEFT did not focus the Focalized UI tab rail'
    if target >= page.tab_count:
        raise AssertionError(f'Tab {target} is outside {page.tab_count} tabs')
    for _ in range(2 * page.tab_count):
        if page.tab == target:
            return page
        if page.focus != FOCUS_SCOPE_TABS:
            page = _press_focalized_ui(camera, 'left', f'{title} tab rail frame')
        key = 'down' if page.tab < target else 'up'
        page = _press_focalized_ui(camera, key, f'{title} tab {target} frame')
        assert page.focus in (FOCUS_SCOPE_ROWS, FOCUS_SCOPE_TABS), page.focus
    if page.tab == target:
        return page
    raise AssertionError(f'{title} did not reach tab {target}: {_snapshot_record(page)}')


def _popup_rows(camera, page):
    assert page.popup_open, 'Focalized UI choice popup is closed'
    assert 0 <= page.popup_focused < page.popup_count, page.popup_focused
    rows = [_app_row(camera, index, option=True) for index in range(page.popup_count)]
    assert rows and all(not row.disabled for row in rows), page.popup_count
    return rows


def _popup_label(camera, index):
    return _page_text(_app_row(camera, index, option=True).label.utf8)


def _setting_value(camera, setting_id, *, until=None, seconds=15):
    from emulator.testbed.guest_calls import guest_call

    if camera.passive_setting_value(setting_id) is not None:
        if until is not None:
            camera.wait_until(lambda: until(camera.passive_setting_value(setting_id)),
                f'setting {setting_id:#x} to become ready', seconds=seconds, track_frames=False)
        return camera.passive_setting_value(setting_id)
    if until is not None:
        raise ValueError(f'No passive observation for setting {setting_id:#x}')

    return guest_call(
        camera.board,
        camera.symbols['ui_setting_current_value'],
        setting_id,
    )


def _move_popup_to(camera, target):
    page = _published_snapshot(camera)
    rows = _popup_rows(camera, page)
    if target >= len(rows):
        raise AssertionError(f'Popup option {target} is outside {len(rows)} rows')
    for _ in range(len(rows)):
        if page.popup_focused == target:
            return page
        previous_cursor = page.popup_focused
        direction = 'down' if page.popup_focused < target else 'up'
        page = _press_focalized_ui(
            camera, direction,
            f'Focalized UI popup frame while moving to option {target}',
            predicate=lambda current: current.popup_open and
                current.popup_focused != previous_cursor)
        _popup_rows(camera, page)
    raise AssertionError(f'Focalized UI popup did not select option {target}')


def _exercise_popup(camera, guide, option_values):
    setting_id = camera.menu()['setting_id']
    assert setting_id > 0, setting_id
    page = _published_snapshot(camera)
    rows = _popup_rows(camera, page)
    labels = [_page_text(row.label.utf8) for row in rows]
    assert len(rows) == len(option_values), (labels, option_values)
    assert len(set(labels)) == len(labels), labels
    current = int(page.popup_current)
    assert 0 <= current < len(rows), current
    assert _setting_value(camera, setting_id) == option_values[current]
    order = [index for index in range(len(rows)) if index != current]
    order.append(current)

    for index in order:
        label = labels[index]
        with guide.step(f'Apply and confirm {label}'):
            selected = _move_popup_to(camera, index)
            assert selected.popup_focused == index, selected.popup_focused
            page = _press_focalized_ui(
                camera, 'ok', 'Focalized UI list frame after applying a choice',
            predicate=lambda current: not current.popup_open, settle=True)
            assert not page.popup_open, 'MENU/OK left the Focalized UI popup open'
            applied = _setting_value(camera, setting_id)
            assert applied == option_values[index], (label, applied, option_values[index])

        # Capture the applied list before opening the popup for the next
        # option. Otherwise the step can end on the popup's opening animation.
        page = _press_focalized_ui(
            camera, 'ok', 'Focalized UI popup frame after reopening a choice',
            predicate=lambda current: current.popup_open and
                current.popup_current == index, settle=True)
        assert page.popup_open and page.popup_current == index, page.popup_current
        assert _popup_label(camera, index) == label
        assert _setting_value(camera, setting_id) == option_values[index]


def _start_shooting(camera, guide):
    opened = camera.focalized_ui_menu.open(camera.board)
    with guide.step('Return to the SHOOTING MENU list' if opened
                    else 'Press MENU to open the SHOOTING MENU list'):
        camera._wait_menu(lambda state: state['navigation']['ready']
            and not state['ui']['busy'] and not state['ui']['pending'])
        session_before = _session_counter_snapshot(camera)
        if opened:
            camera.shooting_menu()
        else:
            camera.press('menu', navigation=True, capture=False)
        page = _wait_focalized_ui_page(
            camera,
            'SHOOTING MENU list frame after MENU',
            lambda current: _page_title(current) == 'SHOOTING MENU'
                and current.focus == FOCUS_SCOPE_ROWS and current.item_count > 0,
            session_before=session_before,
        )
        assert _page_title(page) == 'SHOOTING MENU', _page_title(page)
        assert page.focus == FOCUS_SCOPE_ROWS, 'RIGHT did not enter the shooting list'
        assert _selected_row(page), page.item_count


@walkthrough(
    'Focalized UI shooting settings',
    role='hero',
    feature='focalized_ui',
    hero=option(MENU_STYLE, 'FUJIMOD'),
)
def focalized_ui_shooting(camera, guide):
    _select_fujimod(camera, guide)
    with scenario(guide, 'focalized-list-and-popup'):
        _shooting_settings(camera, guide)


def _select_fujimod(camera, guide):
    # MENU STYLE belongs to the menu-theme card; this showcase owns its
    # FUJIMOD option, not IMAGE QUALITY or FILM SIMULATION.
    styles = choices(camera)
    assert 5 in styles, 'The Focalized UI showcase requires FUJIMOD'
    if styles == [5]:
        assert camera.word('x70_menu_style_selected') == 5
        return
    if (camera.word('x70_menu_style_selected') == 5
            and not camera.focalized_ui_menu.open(camera.board)):
        _start_shooting(camera, guide)
    camera.open_menu_item(MENU_STYLE)
    with guide.step('MENU STYLE choices'):
        observe_options(camera, guide, 'lib-menu-setup/menu_style_item')
    camera.press('back', navigation=True)
    if camera.word('x70_menu_style_selected') != 5:
        index = choose(camera, guide, 5)
        camera.verify_option('menu_style_item', index,
                             lambda camera, guide: reopen(camera, guide, 5))


def _shooting_settings(camera, guide):
    _start_shooting(camera, guide)

    with guide.step(t'Choose {IMAGE_QUALITY.path(relative_to=SHOOTING)}'):
        _focus_stock_row(camera, 'SHOOTING MENU', 'IMAGE QUALITY', IMAGE_QUALITY)

    with guide.step(t'Open {IMAGE_QUALITY} choices'):
        page = _press_focalized_ui(
            camera, 'ok', 'IMAGE QUALITY popup frame',
            predicate=lambda current: bool(current.popup_open
                and current.popup_count), settle=True)
        labels = [_popup_label(camera, index)
                  for index in range(len(_popup_rows(camera, page)))]
        assert set(labels) <= IMAGE_QUALITY_VALUES.keys(), labels

    _exercise_popup(camera, guide, tuple(IMAGE_QUALITY_VALUES[label] for label in labels))

    with guide.step('Return to the shooting menu'):
        page = _press_focalized_ui(
            camera, 'back', 'SHOOTING MENU frame after closing IMAGE QUALITY',
            predicate=lambda current: _page_title(current) == 'SHOOTING MENU'
                and not current.popup_open and current.item_count > 0,
            settle=True)
        assert _page_title(page) == 'SHOOTING MENU' and not page.popup_open

    with guide.step(t'Choose {FILM_SIMULATION.path(relative_to=SHOOTING)}'):
        _focus_stock_row(camera, 'SHOOTING MENU', 'FILM SIMULATION', FILM_SIMULATION)

    with guide.step('Press MENU/OK to open FILM SIMULATION'):
        camera.open_menu_item(FILM_SIMULATION)
        picker = camera.menu()
        assert picker['pointer'] != camera.address('shooting'), picker
        assert picker['raw_items'] and picker['selected_item'] is not None

    with guide.step('Press BACK to return to the shooting menu'):
        session_before = _session_counter_snapshot(camera)
        camera.press('back', navigation=True, capture=False)
        page = _wait_focalized_ui_page(
            camera,
            'SHOOTING MENU frame after FILM SIMULATION',
            lambda current: _page_title(current) == 'SHOOTING MENU' and not current.popup_open,
            session_before=session_before,
        )
        assert not page.popup_open


@walkthrough(
    'Focalized UI setup and time difference',
    role='alternate',
    feature='focalized_ui',
)
def focalized_ui_setup(camera, guide):
    _select_fujimod(camera, guide)
    with scenario(guide, 'focalized-tabs-and-editor'):
        _setup_settings(camera, guide)


def _setup_settings(camera, guide):
    _start_shooting(camera, guide)

    with guide.step('Press LEFT to focus the shooting tab rail'):
        page = _press_focalized_ui(camera, 'left', 'focused shooting tab rail frame')
        assert _page_title(page) == 'SHOOTING MENU', _page_title(page)
        assert page.focus == FOCUS_SCOPE_TABS, 'LEFT did not focus the tab rail'

    with guide.step(t'Choose {SETUP}'):
        page = _move_to_tab(camera, 'SHOOTING MENU', SETUP_TAB)
        assert page.tab == SETUP_TAB, page.tab

    page = _enter_focalized_ui_tab(camera, SETUP_TAB, 'SET-UP')
    assert page.item_count > 0, page.item_count

    with guide.step(t'Choose {SOUND_FLASH.path(relative_to=SETUP)}'):
        _focus_stock_row(camera, 'SET-UP', 'SOUND & FLASH', SOUND_FLASH)

    with guide.step(t'Open {SOUND_FLASH} choices'):
        page = _press_focalized_ui(
            camera, 'ok', 'SOUND & FLASH popup frame',
            predicate=lambda current: bool(current.popup_open
                and current.popup_count), settle=True)
        rows = _popup_rows(camera, page)
        assert len(rows) == len(SOUND_FLASH_VALUES), len(rows)

    _exercise_popup(camera, guide, SOUND_FLASH_VALUES)

    with guide.step('Return to SET-UP'):
        page = _press_focalized_ui(
            camera, 'back', 'SET-UP frame after closing SOUND & FLASH',
            predicate=lambda current: _page_title(current) == 'SET-UP'
                and not current.popup_open and current.item_count > 0,
            settle=True)
        assert _page_title(page) == 'SET-UP' and not page.popup_open

    with guide.step(t'Choose {TIME_DIFFERENCE_ENTRY.path(relative_to=SETUP)}'):
        _focus_stock_row(camera, 'SET-UP', 'TIME DIFFERENCE', TIME_DIFFERENCE_ENTRY)
        page = _press_focalized_ui(
            camera, 'ok', 'TIME DIFFERENCE page frame',
            predicate=lambda current: _page_title(current) == 'TIME DIFFERENCE'
                and not current.popup_open and current.item_count > 0)
        assert _page_title(page) == 'TIME DIFFERENCE'

    with guide.step(
        t'Choose {TIME_DIFFERENCE_EDITOR.path(relative_to=TIME_DIFFERENCE_ENTRY)}'
    ):
        _focus_stock_row(camera, 'TIME DIFFERENCE', 'LOCAL', TIME_DIFFERENCE_EDITOR)

    with guide.step(t'Open {TIME_DIFFERENCE_EDITOR.path()}'):
        camera.press('ok', navigation=True)
        assert camera.focalized_ui_display.owns_display(camera.board)
    from tools.bringup.reference_inputs import firmware_document
    catalog = camera.catalog
    settings = firmware_document(catalog.entry, root=catalog.root)['facts']['menu_setting_names']['value']
    sign_setting = settings['UI_SETP_WORLDSIGN']
    current_sign = _setting_value(camera, sign_setting)
    assert current_sign in (0, 1), current_sign
    changed_sign = 1 - current_sign

    with guide.step('Press UP or DOWN to change TIME DIFFERENCE'):
        camera.press('up' if changed_sign > current_sign else 'down', navigation=True)
        assert camera.focalized_ui_display.owns_display(camera.board)
        assert _setting_value(camera, sign_setting) == current_sign

    with guide.step('Press MENU/OK to apply'):
        camera.press('ok', navigation=True)
        assert camera.focalized_ui_display.owns_display(camera.board)
        assert _setting_value(camera, sign_setting) == changed_sign

    with guide.step('Confirm TIME DIFFERENCE'):
        page = _published_snapshot(camera)
        assert _page_title(page) == 'TIME DIFFERENCE', page
        assert _setting_value(camera, sign_setting) == changed_sign

    with guide.step('Return to SET-UP'):
        page = _press_focalized_ui(
            camera, 'back', 'SET-UP frame after TIME DIFFERENCE',
            predicate=lambda current: _page_title(current) == 'SET-UP'
                and not current.popup_open and current.item_count > 0,
        )
        assert _page_title(page) == 'SET-UP' and not page.popup_open

    with guide.step('Press LEFT to focus the SET-UP tab rail'):
        page = _press_focalized_ui(camera, 'left', 'focused SET-UP tab rail frame')
        assert page.focus == FOCUS_SCOPE_TABS, 'LEFT did not focus the SET-UP tab rail'

    current_tab = page.tab
    with guide.step('Press DOWN to select the next SET-UP tab'):
        page = _press_focalized_ui(camera, 'down', 'next SET-UP tab frame')
        assert page.focus == FOCUS_SCOPE_TABS and page.tab != current_tab, page.tab


@walkthrough(
    'Focalized UI touch scrolling',
    role='test',
    feature='focalized_ui',
)
@needs_capability('touchscreen')
def focalized_ui_touch(camera, guide):
    _start_shooting(camera, guide)
    page = _published_snapshot(camera)
    extent = (page.first_visible, page.visible_count, page.item_count)
    assert _page_title(page) == 'SHOOTING MENU', _page_title(page)
    # The list opens on stock's cursor row, which an earlier guide may have
    # left below the first page; the fling only needs rows below to reach.
    assert page.item_count > 0 and _more_below(page), extent
    first_row = _page_text(_app_row(camera, 0).label.utf8)

    with guide.step('Fling upward to the end of the shooting list'):
        touch_drag(
            camera,
            (360, 400),
            [(360, y) for y in (320, 180, 80)],
            interval=0.015,
        )
        touch_up(camera, (360, 80))
        page = _wait_touch_page(
            camera,
            'the shooting list to settle at its last row',
            lambda current: _page_title(current) == 'SHOOTING MENU'
            and not current.popup_open and current.item_count > 0
            and _more_above(current) and not _more_below(current),
        )
        assert _more_above(page) and not _more_below(page), (
            _more_above(page), _more_below(page))

    with guide.step('Long-press the scrollbar handle and drag it to the top'):
        # Over two rows: a partly shown last row still counts as visible.
        touch_drag(
            camera,
            (360, 240),
            [(360, 340)],
            interval=0.1,
        )
        touch_up(camera, (360, 340))
        page = _wait_touch_page(
            camera,
            'the shooting list to reveal its scrollbar handle',
            lambda current: _page_title(current) == 'SHOOTING MENU'
            and not current.popup_open and current.item_count > 0
            and _more_above(current) and _more_below(current),
            settled=False,
        )
        # The handle's own strip: 5 px wide, 5 px from the screen's edge.
        # The list is still coming to rest when the finger grabs the handle,
        # which has moved on from where it was read: the finger takes it to
        # the screen's top edge, past the top of its track.
        start = (715, _scroll_handle_center_y(page))
        touch_down(camera, start)
        touch_wait(camera, 0.12)
        touch_move(camera, (715, 0))
        touch_wait(camera, 0.04)
        touch_up(camera, (715, 0))
        page = _wait_touch_page(
            camera,
            'the shooting list to return to offset 0',
            lambda current: _page_title(current) == 'SHOOTING MENU'
            and not current.popup_open and current.item_count > 0
            and not _more_above(current),
        )
        assert not _more_above(page), page.first_visible
        assert _page_text(_app_row(camera, 0).label.utf8) == first_row, (
            first_row, _page_text(_app_row(camera, 0).label.utf8))

    with guide.step('Tap the SET-UP tab'):
        # The rail's tabs start at the top of the screen, beside the title.
        tab = (round(page.rows_left / 2), round((SETUP_TAB + .5) * page.tab_height))
        touch_down(camera, tab)
        touch_wait(camera, 0.12)
        touch_up(camera, tab)
        page = _wait_touch_page(
            camera,
            'SET-UP to settle with its first row at the viewport top',
            lambda current: _page_title(current) == 'SET-UP'
            and current.tab == SETUP_TAB
            and not current.popup_open and current.item_count > 0
            and current.focused == 0,
        )
        assert page.tab == SETUP_TAB, page.tab
        assert _page_text(_app_row(camera, 0).label.utf8) == 'DATE/TIME', (
            _page_text(_app_row(camera, 0).label.utf8), page.item_count)
        assert page.focused == 0, page.focused
