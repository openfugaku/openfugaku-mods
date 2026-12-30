"""Camera b5fb5d3898 regressions: full root lists, accent ink and rail focus."""

from tools.walkthroughs.card_json import card_json
import ctypes
from contextlib import nullcontext

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_capability
from tools.walkthroughs.lens import take_photo
from tools.focalized_ui.model import FOCUS_SCOPE_ROWS, FOCUS_SCOPE_TABS
from tools.walkthroughs.call_trace import CallTrace
from tools.walkthroughs.touch import touch_down, touch_drag, touch_up, touch_wait
from tools.walkthroughs.waits import wait_focalized_ui_started
from .focus import _assert_stripe
from .hero import _wait_focalized_ui_page, _wait_touch_page
from .menu_walk import (
    _assert_section, _press_camera_contact, _press_focalized_ui, _rail_tabs,
    _require_stock_cursor_inactive,
    _start_menu, SHOOTING_TABS, TAB_COUNT,
)
from .hero import SECTIONED_MENU

# Every guide here walks the sectioned menu.
WALKTHROUGH_NEEDS_LINKED = (SECTIONED_MENU,)


def _root_tabs(camera):
    """The rail's tabs, as the menu publishes them."""
    return _rail_tabs(camera)


def _group_rows(tabs, root):
    group = [tab for tab in tabs if tab.row_count and tab.node == root]
    return (min(tab.first_row for tab in group),
            max(tab.first_row + tab.row_count for tab in group))


def _assert_root_list(camera, page, target):
    tabs = _root_tabs(camera)
    root = tabs[target].node
    first, end = _group_rows(tabs, root)
    assert page.depth == 1 and page.tab == target and page.focus == FOCUS_SCOPE_ROWS
    described = camera.focalized_ui_menu.describe(camera.board)
    assert described is not None and described.node == root, (described, root)
    assert page.item_count == end - first, ('Partial root list', page.item_count, end - first)
    assert tabs[target].first_row <= page.focused_item < tabs[target].first_row + tabs[target].row_count, (
        page.focused_item, tabs[target].first_row, tabs[target].row_count)
    assert page.first_visible <= page.focused < page.first_visible + page.visible_count
    _assert_section(camera, page)


def _focus_visible(page):
    return page.first_visible <= page.focused < page.first_visible + page.visible_count


@walkthrough('Swipe between shooting and SET-UP full scroll lists', role='test', feature='focalized_ui')
@needs_capability('touchscreen')
def swipe_roots(camera, guide):
    page = _start_menu(camera, guide)
    page = _press_focalized_ui(camera, 'right', 'Shooting list', settle=True)
    shooting_count = page.item_count
    # Visit each own shooting tab, cross the root boundary, then return from
    # SET-UP 1 directly to SHOOTING 5 as reported on the physical camera.
    for target in (1, 2, 3, 4, 5, 4):
        forward = target > page.tab
        start, end = ((650, 240), (450, 240)) if forward else ((450, 240), (650, 240))
        with guide.step(f'Swipe to {"SET-UP 1" if target == 5 else "SHOOTING " + str(target + 1)}'):
            try:
                touch_drag(camera, start, [(round((start[0] + end[0]) / 2), 240), end], interval=.03)
            except RuntimeError:
                from emulator.viewer.x70_110.state import Reader, task_state
                from tools.focalized_ui.drawn_text import Layer, Tree
                _, tasks = task_state(Reader(camera.board))
                toolkit = camera.word('FM_FocalHost__toolkit')
                tree_address = toolkit + camera.word('FM_FocalHost_treeOffset')
                tree = Tree.from_buffer_copy(camera.board.read_memory(tree_address, ctypes.sizeof(Tree)))
                assert toolkit and 0 < tree.count <= tree.capacity <= 4096
                layers = (Layer * tree.count).from_buffer_copy(camera.board.read_memory(
                    tree.layers, ctypes.sizeof(Layer) * tree.count))
                fp = camera.board.native.reg_read(0, '{"Arm32":{"R":11}}')
                guide.report['swipe_failure'] = dict(
                    i2c=card_json(camera.board.native.device_states('i2c-controller')),
                    tasks=tasks, cores=camera.board.execution_boundary()[3],
                    layers=[dict(id=layer.model.id, parent=layer.model.parent, first_child=layer.model.first_child,
                                 next_sibling=layer.model.next_sibling, flags=layer.model.flags) for layer in layers],
                    frame_pointer=fp, stack_words=[camera.word(fp - offset) for offset in range(4, 28, 4)],
                    render=camera.render_wait_probe())
                raise
            touch_up(camera, end)
            page = _wait_touch_page(camera, 'The selected full root list', lambda p:
                p.tab == target and p.focus == FOCUS_SCOPE_ROWS and p.depth == 1
                and _focus_visible(p))
            _assert_root_list(camera, page, target)
            if target < 5:
                assert page.item_count == shooting_count
            # Stock's mode follows the shown root: SET-UP sleeps the sensor.
            mode = camera.catalog.modes['setup' if target == 5 else 'record']
            camera.wait_until(lambda: camera.render_probe()['ui_mode'] == mode,
                              f'stock mode {mode} under tab {target + 1}', seconds=4)
        _assert_stripe(guide, accent=(0, 104, 216) if target == 5 else (185, 16, 0))

    first = page.focused
    with guide.step('Press UP to reach the preceding shooting section'):
        page = _press_focalized_ui(camera, 'up', 'The preceding shooting row', settle=True)
        assert page.focused < first and page.tab == 3 and page.item_count == shooting_count, (
            page.focused, first, page.tab, page.item_count, shooting_count)
    with guide.step('Press DOWN to return to SHOOTING 5'):
        page = _press_focalized_ui(camera, 'down', 'The first SHOOTING 5 row', settle=True)
        _assert_root_list(camera, page, 4)


def _wait_mode(camera, name, description):
    mode = camera.catalog.modes[name]
    camera.wait_until(lambda: camera.render_probe()['ui_mode'] == mode, description, seconds=4)


@walkthrough('Renderer failure returns to shooting with the stock menu closed',
             role='test', feature='focalized_ui')
def cursor_free_failure(camera, guide):
    from emulator.testbed.guest_calls import guest_call

    def fail_and_wait():
        guest_call(camera.board, camera.symbols['FM_FocalHost_fail'], 0xfffffc18)
        camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == 0
            and camera.render_probe()['ui_mode'] == camera.catalog.modes['record']
            and not camera.focalized_ui_display.owns_display(camera.board),
            'live view after renderer failure', seconds=6, track_frames=False)
        assert not camera.menu_is_open()

    with _require_stock_cursor_inactive(camera) as supported:
        displays = (False, True) if supported else (False,)
        for in_setup in displays:
            _press_camera_contact(camera, 'menu')
            page = _wait_focalized_ui_page(camera, 'the Shooting menu', lambda p: p.depth == 1)
            if in_setup:
                _press_camera_contact(camera, 'left')
                page = _wait_focalized_ui_page(camera, 'the tab rail',
                    lambda p: p.focus == FOCUS_SCOPE_TABS)
                while page.tab < SHOOTING_TABS:
                    next_tab = page.tab + 1
                    _press_camera_contact(camera, 'down')
                    page = _wait_focalized_ui_page(camera, f'tab {next_tab + 1}',
                        lambda p: p.tab == next_tab)
                camera.wait_until(lambda: camera.render_probe()['ui_mode'] == camera.catalog.modes['setup'],
                    'Set-Up ready', seconds=4, track_frames=False)
            fail_and_wait()
        _press_camera_contact(camera, 'menu')
        _wait_focalized_ui_page(camera, 'Focalized MENU after renderer recovery', lambda p: p.depth == 1)
        assert camera.focalized_ui_display.owns_display(camera.board)
        fail_and_wait()
        with guide.step('The camera returns to live view after renderer recovery'):
            assert camera.render_probe()['ui_mode'] == camera.catalog.modes['record']


def _wait_shooting_owner(camera, owner):
    """Closing hands back exactly what the shooting display had: Focal may own
    it (its shooting layer). Stock turns the panel off and on as it leaves
    SET-UP, and the owner returns with the panel."""
    camera.wait_until(lambda: camera.focalized_ui_display.owns_display(camera.board) == owner,
                      "the shooting display's own owner", seconds=1, track_frames=False)


@walkthrough('SET-UP tabs put the camera in its SET-UP mode', role='test', feature='focalized_ui')
def setup_mode(camera, guide):
    # beep_submit_1501 is the audio queue boundary, after Fuji's sound policy.
    sound_submit = {'x70-110': 0x00981e58, 'xe2-411': 0x0098fe28, 'xe2s-111': 0x0098fe28}
    shooting_owner = camera.focalized_ui_display.owns_display(camera.board)
    with _require_stock_cursor_inactive(camera) as cursor_free:
        # Stock's SET-UP mode sleeps the sensor on the real camera.
        _press_camera_contact(camera, 'menu')
        _wait_focalized_ui_page(camera, 'the SHOOTING MENU', lambda p:
            p.depth == 1 and p.tab == 0 and p.item_count > 0)
        assert camera.render_probe()['ui_mode'] == camera.catalog.modes['record']
        _press_camera_contact(camera, 'left')
        _wait_focalized_ui_page(camera, 'the tab rail', lambda p: p.focus == FOCUS_SCOPE_TABS)

        def move(key, target):
            _press_camera_contact(camera, key)
            _wait_focalized_ui_page(camera, f'tab {target + 1}',
                lambda p: p.tab == target and p.focus == FOCUS_SCOPE_TABS)

        for target in range(1, SHOOTING_TABS):
            move('down', target)
        address = sound_submit[camera.catalog.entry['id']] if cursor_free else None
        audio = CallTrace(camera, {'sound submission': address}) if address else nullcontext()
        # Stock's mode follows the root by direct call: the menu driver sends
        # stock no key for a crossing.
        driver = CallTrace(camera, {'menu driver key': camera.symbols['x70_menu_driver_body_send']})
        with driver, audio as trace:
            for crossing, (key, target, mode) in enumerate((
                    ('down', SHOOTING_TABS, 'setup'), ('up', SHOOTING_TABS - 1, 'record'),
                    ('down', SHOOTING_TABS, 'setup')), 1):
                label = f'crossing {crossing} to {mode}'
                if trace:
                    trace.label(label)
                move(key, target)
                _wait_mode(camera, mode, f'stock {mode} mode under tab {target + 1}')
                if trace:
                    # Capture delayed duplicate clicks as well as the first submission.
                    deadline = camera.board.virtual_ticks + 6_000_000
                    camera.wait_until(lambda: camera.board.virtual_ticks >= deadline,
                        'operation sound to settle', seconds=1, until_tick=deadline, track_frames=False)
                    assert sum(trace.calls[label]['sound submission'].values()) == 1, trace.report()
                assert camera.focalized_ui_display.owns_display(camera.board)
                assert camera.word('Focalized_sessionPhase') == 2
        assert not driver.calls, driver.report()
        move('down', SHOOTING_TABS + 1)
        assert camera.focalized_ui_display.owns_display(camera.board)
        assert camera.render_probe()['ui_mode'] == camera.catalog.modes['setup']
        _press_camera_contact(camera, 'right')
        _wait_focalized_ui_page(camera, 'the selected SET-UP rows',
                               lambda p: p.focus == FOCUS_SCOPE_ROWS)
        _press_camera_contact(camera, 'back')
        camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board)
                          and camera.render_probe()['ui_mode'] == camera.catalog.modes['record']
                          and not camera.menu_is_open(), 'the shooting display', seconds=6,
                          track_frames=False)
        with guide.step('Closing from SET-UP returns to the shooting display'):
            assert camera.word('Focalized_sessionPhase') == 0
            _wait_shooting_owner(camera, shooting_owner)


@walkthrough('BACK from a SET-UP tab closes the menu', role='test')
def setup_back_closes(camera, guide):
    # Camera kit 125 (combined-20): BACK from SET-UP left the menu CLOSING on its
    # last frame. Stock turns the panel off and on as it leaves SET-UP, and Focal
    # held its output for a stock frame stock does not report while GL is shown.
    wait_focalized_ui_started(camera)
    shooting_owner = camera.focalized_ui_display.owns_display(camera.board)
    camera.press('menu', capture=False)
    camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == 2, 'the menu open', seconds=4)
    camera.press('left', capture=False)
    for _ in range(SHOOTING_TABS):
        camera.press('down', capture=False)
    _wait_mode(camera, 'setup', 'stock SET-UP mode under the first SET-UP tab')
    camera.press('right', capture=False)
    camera.press('back', capture=False)
    camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == 0, 'the menu closed', seconds=4)
    with guide.step('BACK from SET-UP returns to the shooting display'):
        assert camera.render_probe()['ui_mode'] == camera.catalog.modes['record']
        _wait_shooting_owner(camera, shooting_owner)


def _assert_section_shown(camera, page, target):
    """A selected tab's section shows whole when it fits, otherwise from its
    first row."""
    tabs = _root_tabs(camera)
    group_first, _ = _group_rows(tabs, tabs[target].node)
    first = tabs[target].first_row - group_first
    end = first + tabs[target].row_count
    if target < SHOOTING_TABS:
        # Headings and cards have different heights. The rail publishes the
        # actual boundary in the scrolling list.
        assert page.first_visible <= first < page.first_visible + page.visible_count
        assert _focus_visible(page)
        return
    top, bottom = page.rows_scroll_offset, page.rows_scroll_offset + page.rows_height
    shown = (first * page.row_height >= top - .5, end * page.row_height <= bottom + .5)
    where = (target, first, end, page.row_height, top, bottom)
    if tabs[target].row_count * page.row_height <= page.rows_height:
        assert all(shown), ('Section not shown whole', where)
    else:
        assert abs(first * page.row_height - top) <= .5, ('Section not shown from its first row', where)


@walkthrough('Tap each tab to show its whole section', role='test', feature='focalized_ui')
@needs_capability('touchscreen')
def tap_tabs(camera, guide):
    page = _start_menu(camera, guide)
    # Down and up the shooting rail, across to SET-UP and back.
    for target in (2, 4, 1, 3, 0, 6, SHOOTING_TABS - 1):
        with guide.step(f'Tap tab {target + 1}'):
            tab = (round(page.rows_left / 2), round((target + .5) * page.tab_height))
            touch_down(camera, tab)
            touch_wait(camera, 0.12)
            touch_up(camera, tab)
            page = _wait_touch_page(camera, 'The tapped tab\'s section', lambda p:
                p.depth == 1 and p.tab == target and p.focus == FOCUS_SCOPE_ROWS)
            # Focus is on the section's first row that can take it.
            tabs = _root_tabs(camera)
            assert 0 <= page.focused_item - tabs[target].first_row < tabs[target].row_count, (
                target, page.focused_item, tabs[target].first_row)
            _assert_section_shown(camera, page, target)


def _browse_rail(camera, guide, key, direction):
    page = _start_menu(camera, guide)
    for _ in range(page.tab_count):
        target = (page.tab + direction) % page.tab_count
        with guide.step(f'Press {key.upper()} to select tab {target + 1}'):
            page = _press_focalized_ui(camera, key, 'The next focused tab', settle=True,
                predicate=lambda p: p.tab == target and p.focus == FOCUS_SCOPE_TABS)
            assert page.focus == FOCUS_SCOPE_TABS and page.tab == target
            tabs = _root_tabs(camera)
            if tabs[target].row_count:
                # Every section of the tab's root shows as one list.
                first, end = _group_rows(tabs, tabs[target].node)
                assert page.item_count == end - first, ('Partial root list', target,
                                                        page.item_count, end - first)
                page = _wait_focalized_ui_page(camera, 'The section at rest', lambda p:
                    p.tab == target and not camera.word(camera.symbols['FM_FocalHost_animationRunning']))
                _assert_section_shown(camera, page, target)


@walkthrough('Browse the entire tab rail with DOWN', role='test', feature='focalized_ui')
def rail_down(camera, guide):
    _browse_rail(camera, guide, 'down', 1)


@walkthrough('Browse the entire tab rail with UP', role='test', feature='focalized_ui')
def rail_up(camera, guide):
    _browse_rail(camera, guide, 'up', -1)


def _enter_tabs(camera, guide, targets):
    page = _start_menu(camera, guide)
    for target in targets:
        while page.tab != target:
            forward = (target - page.tab) % page.tab_count
            key = 'down' if forward <= page.tab_count // 2 else 'up'
            next_tab = (page.tab + (1 if key == 'down' else -1)) % page.tab_count
            with guide.step(f'Press {key.upper()} to select tab {next_tab + 1}'):
                page = _press_focalized_ui(camera, key, 'The selected rail tab', settle=True,
                    predicate=lambda p: p.tab == next_tab and p.focus == FOCUS_SCOPE_TABS)
        key = 'right' if target % 2 else 'ok'
        with guide.step(f'Press {key.upper()} to enter tab {target + 1}'):
            page = _press_focalized_ui(camera, key, 'The full root list', settle=True,
                predicate=lambda p: p.tab == target and p.focus == FOCUS_SCOPE_ROWS
                and _focus_visible(p))
            _assert_root_list(camera, page, target)
        _assert_stripe(guide, accent=(0, 104, 216) if target >= 5 else (185, 16, 0))
        page = _press_focalized_ui(camera, 'left', 'The focused tab rail', settle=True)
        assert page.focus == FOCUS_SCOPE_TABS


# Each browse direction, shooting entry and SET-UP entry is an independent check. Each
# bounded guide retains every tab assertion within the walkthrough CPU budget.
@walkthrough('Enter each shooting tab with RIGHT or OK', role='test', feature='focalized_ui')
def enter_shooting(camera, guide):
    _enter_tabs(camera, guide, range(1, 5))


@walkthrough('Enter each SET-UP tab with RIGHT or OK', role='test', feature='focalized_ui')
def enter_setup(camera, guide):
    _enter_tabs(camera, guide, range(5, TAB_COUNT))


@walkthrough('Review shooting, SET-UP and playback in both tab focus states', role='test', feature='focalized_ui')
def review(camera, guide):
    from fujimod.walkthroughs import ref
    from .menu_walk import _wait_focalized_ui_page

    def capture(section, title):
        page = _wait_focalized_ui_page(camera, section + ' root layout', lambda p:
            p.depth == 1 and p.text(p.title) == title and p.rows_left == 102)
        if page.focus == FOCUS_SCOPE_TABS:
            page = _press_focalized_ui(camera, 'right', 'List focus', settle=True)
        with guide.step(section + '-list'):
            assert page.focus == FOCUS_SCOPE_ROWS and page.rows_left == 102
        with guide.step(section + '-rail'):
            page = _press_focalized_ui(camera, 'left', 'Tab bar focus', settle=True)
            assert page.focus == FOCUS_SCOPE_TABS and page.rows_left == 102
        camera.press('right', navigation=True)

    camera.select_menu_item(ref(menu='ui_shooting_menu_node', key=0x8d))
    capture('shooting', 'SHOOTING MENU')
    camera.select_menu_item(ref(menu='ui_setup_menu_node', key=0x44))
    capture('setup', 'SET-UP')
    camera.press('back', navigation=True)
    photo = take_photo(camera)
    camera.enter_playback(photo)
    camera.press('menu', navigation=True, capture=False)
    _wait_focalized_ui_page(camera, 'Playback root', lambda p:
        p.text(p.title) == 'PLAYBACK MENU' and p.item_count > 0)
    capture('playback', 'PLAYBACK MENU')
