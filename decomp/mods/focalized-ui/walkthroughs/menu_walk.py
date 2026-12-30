"""Inspect every Focalized UI tab, popup and direct submenu with native inputs."""

from contextlib import contextmanager

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_capability, needs_stock
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.lens import declare_lens, take_photo
from tools.walkthroughs import menu_crawl
from tools.walkthroughs.added_choices import popup_problems, record_problems
from tools.walkthroughs.waits import wait_focalized_ui_started
from tools.walkthroughs.call_trace import CallTrace
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.focalized_ui.model import (
    FOCUS_SCOPE_ROWS,
    FOCUS_SCOPE_TABS,
    MenuActionKind,
)

from .hero import (
    _app_row,
    _continuous_gl,
    _app_snapshot,
    _page_text,
    _page_title,
    _published_snapshot,
    _screen_rows,
    _snapshot_record,
    _snapshot_state,
    _counter_delta,
    _session_counter_snapshot,
    _session_timeout_report,
    _wait_focalized_ui_page,
)
from .hero import SECTIONED_MENU

# Every guide here walks the sectioned menu.
WALKTHROUGH_NEEDS_LINKED = (SECTIONED_MENU,)


SHOOTING_TABS = 5
SETUP_TABS = 3
TAB_COUNT = SHOOTING_TABS + SETUP_TABS


def _rail_tab_count(camera):
    """The native tabs, then MY MENU where the body links it as a root page
    after SET-UP (FM_ModMenu_rootPages)."""
    return TAB_COUNT + ('Focalized_sessionMyMenuBody' in camera.symbols)
MAX_ROWS = 256
STEP_HOLD_SECONDS = 0.05


def _step(guide, title):
    return guide.step(title, hold=STEP_HOLD_SECONDS)


@contextmanager
def _require_stock_cursor_inactive(camera, *, direct_wb=False):
    """Catch even briefly opened native cursors on the cursor-free adapters."""
    activation_store = {'x70-110': 0x00f5bcc8, 'xe2-411': 0x00f7387c}
    address = activation_store.get(camera.catalog.entry['id'])
    if direct_wb:
        # All three direct WB targets set cursor.active at this instruction.
        address = camera.symbols['menu_cursor_dispatch_event'] + 0x168
    if address is None:
        yield False
        return
    with CallTrace(camera, {'native cursor activation': address}) as native:
        yield True
    assert not native.calls, native.report()


def _press_camera_contact(camera, key):
    """Send a physical key without requiring the stock row presenter."""
    if key == "menu":
        wait_focalized_ui_started(camera)
    if camera.catalog.entry['id'] != 'xe2-411':
        camera.press(key, navigation=True, capture=False)
        return
    with camera.guide.action(navigation=True, capture=False):
        try:
            camera._record_key_contact(key)
        finally:
            camera.input_index = None


def _focus_option(camera, count, option, description):
    """Focus `option` in the open popup of `count` rows from the row it opened
    on: stock opens RESIZE and SLIDE SHOW on the row used last."""
    from .hero import _wait_focalized_ui_page
    page = _wait_focalized_ui_page(camera, description, lambda p: p.popup_open and p.popup_count == count, settle=True)
    while page.popup_focused != option:
        focus = page.popup_focused + (1 if option > page.popup_focused else -1)
        _press_camera_contact(camera, 'down' if focus > page.popup_focused else 'up')
        page = _wait_focalized_ui_page(camera, description, lambda p: p.popup_open and p.popup_focused == focus, settle=True)


def _press_focalized_ui(camera, key, description, *, predicate=None, settle=False):
    """Wait for native menu state; illustrations use the shared display gate."""
    display = camera.focalized_ui_display
    if not display.owns_display(camera.board):
        raise AssertionError(f"Focalized UI does not own the display before {key}")
    previous = _published_snapshot(camera)
    previous_state = _snapshot_state(previous)
    before = _session_counter_snapshot(camera) if settle else None
    found = {}

    def ready():
        if not display.owns_display(camera.board):
            return False
        current = _app_snapshot(camera)
        if current is None or _snapshot_state(current) == previous_state:
            return False
        if predicate is not None and not predicate(current):
            return False
        if settle:
            counters = _session_counter_snapshot(camera)
            advanced = _counter_delta(before['last_input'],
                                      counters['last_input'])
            shown = _counter_delta(counters['last_input'], counters['presented'])
            if not 0 < advanced < 0x80000000 or shown >= 0x80000000:
                return False
        found["page"] = current
        return True

    with camera.observe_input(_continuous_gl(camera)):
        camera.press(key, navigation=True, capture=False)
        try:
            camera.wait_until(ready, description, seconds=15, track_frames=False)
        except TimeoutError as error:
            if before is None:
                raise
            report = _session_timeout_report(camera, before)
            raise TimeoutError(f"{error}; {report}") from error
    return found["page"]


def _rail_tabs(camera):
    """The rail's tabs, as the menu publishes them, waiting out a write."""
    found = {}

    def ready():
        found['tabs'] = camera.focalized_ui_menu.rail_tabs(camera.board)
        return found['tabs'] is not None

    camera.wait_until(ready, 'the published rail tabs', seconds=5, track_frames=False)
    return found['tabs']


def _assert_section(camera, page):
    """Match the rail's tab to the root list, including the bottom clamp."""
    if page.depth != 1 or page.focus == FOCUS_SCOPE_TABS:
        return
    tabs = _rail_tabs(camera)
    # The list holds every section of the selected tab's root.
    own = [i for i, tab in enumerate(tabs)
           if tab.row_count and tab.node == tabs[page.tab].node]
    first = min(tabs[i].first_row for i in own)
    index = page.focused_item
    if not page.first_visible <= page.focused < page.first_visible + page.visible_count:
        index = first + (page.item_count - 1 if page.first_visible and
            page.first_visible + page.visible_count == page.item_count else page.first_visible)
    expected = next(i for i in own if tabs[i].first_row <= index <
                    tabs[i].first_row + tabs[i].row_count)
    assert page.tab == expected, ('Rail does not follow list position',
        expected, page.tab, page.first_visible, page.focused)


def _assert_shooting_heading(camera):
    resources = {0:0x12d, 1:0x125, 5:0x12e, 8:0x12f, 11:0x130,
        14:0xde0, 15:0xde0, 29:0x12b, 31:0xf4, 32:0x131,
        33:0x128, 34:0x129, 35:0x12a, 36:0x127, 37:0x128, 44:0x126}
    mode = camera.word(camera.word('ov48_ui'))
    variant = camera.word(camera.word('ov48_parameters') + 0xe33c)
    resource = 0xde0 if 4 <= variant <= 6 else resources.get(mode, 0)
    expected = camera._menu_references().resources.text(resource)[0]
    rows = _screen_rows(camera, _published_snapshot(camera))
    heading = next(index for index, row in enumerate(rows) if _page_text(row.label.utf8) == 'EXPOSURE')
    row = rows[heading + 1]
    label = _page_text(row.label.utf8)
    if 33 <= mode <= 36:
        assert row.disabled and label == expected, (
            "Stock exposure heading", mode, expected, _row_record(row))
    else:
        assert label in ('SCENE POSITION', expected), (mode, expected, _row_record(row))
    return dict(mode=mode, resource=resource, label=label)


def _row_record(row):
    return {
        "label": _page_text(row.label.utf8),
        "value": _page_text(row.value.utf8),
        "disabled": bool(row.disabled),
        "opens": bool(row.opens),
        "action_kind": int(row.action_kind),
        "icon": bool(row.icon_role or row.icon_glyph or row.icon_vector),
        "icon_id": (int(row.icon_role), int(row.icon_glyph), int(row.icon_vector)),
    }


def _page_row_problems(rows):
    """A page's rows are each listed once with a single-spaced label, and draw
    an icon when any row on the page does. Rows that share a label are told
    apart by their icon (RECIPES' C1..C7 CREATE NEW)."""
    rows = [row for row in rows if row["action_kind"] != MenuActionKind.HEADING]
    labels = [row["label"] for row in rows]
    shown = [(row["label"], row.get("icon_id")) for row in rows]
    problems = {
        "duplicate": sorted({label for label, icon in shown if shown.count((label, icon)) > 1}),
        "spacing": [label for label in labels if not label or label != " ".join(label.split())],
    }
    if any(row["icon"] for row in rows) and not all(row["icon"] for row in rows):
        problems["icon"] = [row["label"] for row in rows if row["icon"]]
        problems["iconless"] = [row["label"] for row in rows if not row["icon"]]
    return {kind: found for kind, found in problems.items() if found}


def _highlight_drift(camera):
    """How far the rows' focus highlight sits from the focused row's cell, in
    pixels (top, bottom), or None when the list draws no highlight or the
    focused row is off screen."""
    from tools.focalized_ui.drawn_text import shown_layer_frames
    from tools.focalized_ui.observation import child_id

    if 'FM_FocalHost_animationRunning' in camera.symbols:
        try:
            camera.wait_until(lambda: not camera.word('FM_FocalHost_animationRunning'),
                              'focus motion to settle', seconds=2, track_frames=False)
        except (TimeoutError, RuntimeError):
            return None  # a screen that keeps moving (a caret blinks) draws no settled highlight
    seen = camera.focalized_ui_menu.observed(camera.board)
    if seen is None or not seen.list or seen.picker or not 0 <= seen.focused_index < seen.row_count:
        return None
    highlight, cell = child_id(seen.list, 0), child_id(seen.list, seen.focused_index + 1)
    frames = shown_layer_frames(camera.board, camera.symbols, (highlight, cell))
    if highlight not in frames or cell not in frames:
        return None
    return (round(frames[highlight][1] - frames[cell][1]),
            round(frames[highlight][3] - frames[cell][3]))


def _option_icons(options):
    """The icon each of an open list's option records draws, or None for none."""
    return [option["icon_id"] if option["icon"] else None for option in options]


def _focal_page_problems(camera):
    """The checks every settled Focal screen passes, whatever reached it: its
    rows (_page_row_problems), focus on a listed and shown row, the highlight
    on that row, every label fitting and every popup option labeled or drawn as an icon."""
    page = _published_snapshot(camera)
    problems = {}
    if page.item_count:
        problems.update(_page_row_problems(_screen_records(camera, page)))
        if not 0 <= page.focused < page.item_count:
            problems['focus'] = (int(page.focused), int(page.item_count))
        elif (page.focus == FOCUS_SCOPE_ROWS and not page.popup_open and not
              page.first_visible <= page.focused < page.first_visible + page.visible_count):
            problems['focus_hidden'] = (int(page.focused), int(page.first_visible),
                                        int(page.visible_count))
    if page.popup_open and page.popup_count:
        options = [_row_record(_app_row(camera, index, option=True))
                   for index in range(page.popup_count)]
        # IMAGE SIZE's L, M and S options are icons alone.
        blank = [index for index, option in enumerate(options)
                 if not option["label"].strip() and not option["icon"]]
        if blank or not 0 <= page.popup_focused < page.popup_count:
            problems['popup'] = dict(blank=blank, focused=int(page.popup_focused),
                                     count=int(page.popup_count))
        icons = popup_problems(camera, _option_icons(options))
        if icons:
            problems['added_choice_icons'] = icons
    elif page.focus == FOCUS_SCOPE_ROWS and not page.popup_open:
        drift = _highlight_drift(camera)
        if drift is not None and max(map(abs, drift)) > 1:
            problems['highlight'] = drift
    unfit = camera.word(_unfit_labels_symbol(camera))
    if unfit:
        problems['unfit_labels'] = unfit
    return problems


def _stock_arrow(camera, level):
    """Whether stock draws its RIGHT arrow on the focused row: always on a
    top-level menu's, and on a list's unless its predicate hides it there.
    None on a mod's page, whose rows keep their kind's arrow."""
    if level == 0:
        return True
    import struct
    from emulator.testbed.guest_calls import guest_call

    def call(name, *args):
        return guest_call(camera.board, camera.symbols[name], *args)
    menu = camera.menu()
    node = camera._menu_references().stock.nodes.get(menu['pointer'])
    if node is None:
        return None
    request = call('x70_malloc', 40)
    try:
        camera.board.write_memory(request, struct.pack('<10I', node['code'], node['setting'],
            menu['raw_items'][menu['cursor']]['value'], *[0] * 7))
        return not call('overlay_alternate_choice_is_enabled', request)
    finally:
        call('x70_free', request)


def _screen_records(camera, page):
    return [_row_record(row) for row in _screen_rows(camera, page)]


def _finish_summary(summary):
    summary["disabled_rows"] = [
        {"row_index": index, "row": row["label"]}
        for index, row in enumerate(summary["rows"], start=1)
        if row["disabled"]
    ]
    summary["row_count"] = len(summary["rows"])
    summary["visited_row_count"] = len(summary["visited_rows"])
    mismatches = [entry for screen in (summary, *summary["submenus"])
                  for entry in screen.get("arrow_mismatches", ())]
    assert not mismatches, ("Rows whose arrow differs from stock's", mismatches)
    drifts = [entry for screen in (summary, *summary["submenus"])
              for entry in screen.get("highlight_drift", ())]
    assert not drifts, ("Rows whose focus highlight is off the row", drifts)
    pages = {screen.get("path", summary["page_title"]): _page_row_problems(screen["rows"])
             for screen in (summary, *summary["submenus"])}
    pages = {page: found for page, found in pages.items() if found}
    assert not pages, ("Pages with duplicate, mis-spaced or iconless rows", pages)
    return summary


def _fail_setup_page(guide, label, target, page, reason):
    screenshot = guide.report["steps"][-1]["screenshot"]
    failure = {
        "tab": label,
        "tab_index": int(page.tab) if page is not None else target,
        "page_title": _page_title(page) if page is not None else None,
        "content_available": False,
        "rows": [],
        "visited_rows": [],
        "popups": [],
        "pickers": [],
        "submenus": [],
        "deeper_submenus": [],
        "failures": [
            {
                "reason": reason,
                "screenshot": screenshot,
                "page": _snapshot_record(page) if page is not None else None,
            }
        ],
    }
    guide.report["menu_walk"] = failure
    raise AssertionError(f"{label}: {reason}; failing frame: {screenshot}")


def _popup_option(page):
    assert page.popup_open and 0 <= page.popup_focused < page.popup_count, page
    return _page_text(page.popup_focused_label.utf8)


def _popup_focus_key(page):
    """The popup's focus, read without guest calls (wait predicates cannot run them)."""
    return (int(page.popup_focused), int(page.popup_current), int(page.popup_count),
            _page_text(page.popup_focused_label.utf8))


def _row_path(title, label):
    return f"{title} > {label}"


def _record_walk_failure(camera, guide, screen_report, path, error):
    camera._input_packet = None
    page = _app_snapshot(camera)
    with _step(guide, f"Capture failure frame for {path}"):
        pass
    screenshot = guide.report["steps"][-1]["screenshot"]
    failure = {
        "path": path,
        "reason": str(error),
        "screenshot": screenshot,
        "page": _snapshot_record(page) if page is not None else None,
        "session": {key: camera.word(camera.symbols[key]) for key in
                    ('session_error', 'Focalized_sessionPhase', 'Focalized_sessionAppChoice', 'requested')
                    if key in camera.symbols},
    }
    screen_report.setdefault("failures", []).append(failure)
    raise AssertionError(f"{path}: {error}; failing frame: {screenshot}") from error


def _inspect_live_picker(camera, guide, screen_report, row, path, before):
    from .live_picker import choose_every_option, stock_key
    from .submenu_types import _press_picker_key

    # Every option of each live picker has its own walkthrough
    # (submenu_types); the walk applies the next one and restores the opener.
    page = _published_snapshot(camera)
    result = choose_every_option(camera, guide,
                                 indices=[(page.popup_current + 1) % page.popup_count])
    closed = _press_picker_key(camera, 'back', f'{path} list after live picker',
                                   lambda current: not current.popup_open)
    from .hero import _setting_value
    assert _setting_value(camera, result['setting']) == stock_key(result['keys'][result['initial']])
    after = _snapshot_state(closed)
    changed = {key: (value, after.get(key)) for key, value in before.items()
               if not key.startswith('popup_') and value != after.get(key)}
    assert not changed, (path, 'Live picker did not restore its opening value and parent', changed)
    screen_report['pickers'].append(dict(
        path=path, screen_kind='live_picker', original_value=_row_record(row)['value'],
        options_seen=result['labels'], option_values=result['keys'],
        option_count=len(result['keys']), restored_initial=True, closed_with_back=True,
        value_unchanged=True))
    return 'live_picker'


def _inspect_choice(camera, guide, page, screen_report, row, path):
    assert row.action_kind == 0 and not row.disabled, _row_record(row)
    before = _snapshot_state(page)
    original_value = _row_record(row)["value"]
    try:
        page = _press_focalized_ui(
            camera,
            "ok",
            f"{path} choice screen frame",
            predicate=lambda current: current.popup_open
            and current.popup_count > 0,
            settle=True,
        )
    except (TimeoutError, AssertionError) as error:
        _record_walk_failure(camera, guide, screen_report, path, error)
    if camera.menu().get('screen_kind') == 'live_picker':
        try:
            return _inspect_live_picker(camera, guide, screen_report, row, path, before)
        except (TimeoutError, AssertionError) as error:
            _record_walk_failure(camera, guide, screen_report, path, error)
    option_rows = [_app_row(camera, index, option=True) for index in range(page.popup_count)]
    icons = popup_problems(camera, _option_icons([_row_record(option_row) for option_row in option_rows]))
    assert not icons, (path, 'Added choices with no icon or another choice\'s', icons)
    first_signature = _popup_focus_key(page)
    first_option = _popup_option(page)
    options = [first_option]
    seen = {first_signature}
    visible_options = []

    for option_row in option_rows:
        option = {
            "label": _page_text(option_row.label.utf8),
            "icon_role": int(option_row.icon_role),
            "label_role": int(option_row.label_role),
            "value_icon_role": int(option_row.value_icon_role),
            "value_vector_role": int(option_row.value_vector_role),
            "disabled": bool(option_row.disabled),
        }
        # Stock's option lists draw no arrow, even on an option that opens a page.
        assert not option_row.opens, (path, option)
        if option not in visible_options:
            visible_options.append(option)

    wrapped = False

    menu = camera.menu()
    selectable = [entry['index'] for entry, status in zip(menu['raw_items'], menu['item_statuses'])
                  if status < 2]
    assert page.popup_focused in selectable, (path, page.popup_focused, selectable)
    # Rows that share one option list (every control binding) navigate it
    # through the same popup; walk each list once and compare the others.
    walked = camera.__dict__.setdefault('_walked_popup_options', set())
    options_key = repr((visible_options, selectable))
    repeated = options_key in walked
    walked.add(options_key)
    if len(selectable) == 1 or repeated:
        wrapped = True
    for _ in range(len(selectable)):
        if wrapped:
            break
        previous_focus = _popup_focus_key(page)
        try:
            page = _press_focalized_ui(
                camera,
                "down",
                f"{path} next option frame",
                predicate=lambda current: current.popup_open
                and current.popup_count > 0
                and _popup_focus_key(current) != previous_focus,
            )
        except (TimeoutError, AssertionError) as error:
            _record_walk_failure(camera, guide, screen_report, path, error)
        signature = _popup_focus_key(page)
        if signature == first_signature:
            wrapped = True
            break
        assert signature not in seen, (path, signature)
        seen.add(signature)
        options.append(_popup_option(page))
    else:
        raise AssertionError(f"{path} popup exceeded its option-navigation limit")
    if not wrapped:
        raise AssertionError(f"{path} popup navigation did not return to its first option")

    try:
        closed = _press_focalized_ui(
            camera,
            "back",
            f"{path} list frame after BACK",
            predicate=lambda current: not current.popup_open
            and current.tab == page.tab
            and current.depth == before['depth']
            and _page_title(current) == before['title']
            and current.item_count > 0,
            settle=True,
        )
    except (TimeoutError, AssertionError) as error:
        _record_walk_failure(camera, guide, screen_report, path, error)
    # The app keeps the closed popup's fields until the next popup opens, so
    # only the parent page (and the focused row's value) is compared here.
    assert not closed.popup_open, (path, "BACK left the popup open")
    after = _snapshot_state(closed)
    changed = {key: (before[key], after[key]) for key in before
               if not key.startswith("popup_") and before[key] != after.get(key)}
    assert not changed, (
        path,
        "BACK changed the parent page or applied an option: " + repr(changed),
    )
    screen_report["popups"].append(
        {
            "path": path,
            "original_value": original_value,
            "options_seen": options,
            "option_count": len(visible_options),
            "selectable_option_steps": len(options),
            "visible_options": visible_options,
            "wrapped_to_start": wrapped,
            "repeats_walked_options": repeated,
            "closed_with_back": True,
            "value_unchanged": True,
        }
    )
    return 'popup'


def _custom_setting_film_left(camera, guide):
    """Stock returns to C1 on LEFT; the retained film wheel must not survive."""
    opening = _published_snapshot(camera)
    with _step(guide, 'Open C1'):
        page = _press_focalized_ui(camera, 'ok', 'C1 navigation page', predicate=lambda current:
            current.depth == opening.depth + 1 and _page_title(current) == 'CUSTOM 1',
            settle=True)
    with _step(guide, 'Choose FILM SIMULATION in C1'):
        for _ in range(page.item_count):
            if _page_text(page.focused_label.utf8) == 'FILM SIMULATION':
                break
            page = _press_focalized_ui(camera, 'down', 'Next C1 setting', settle=True)
        assert _page_text(page.focused_label.utf8) == 'FILM SIMULATION'
    parent = camera.menu()
    original = parent['raw_items'][parent['cursor']]['current_value']
    _press_focalized_ui(camera, 'ok', 'C1 film choices', predicate=lambda current:
        current.popup_open, settle=True)
    with _step(guide, 'View the C1 film choices'):
        choices = camera.menu()
        assert choices['owner'] == 'focalized-ui' and choices['screen_kind'] == 'popup', choices
    with _step(guide, 'Return to C1 with LEFT'):
        _press_focalized_ui(camera, 'left', 'C1 after leaving FILM SIMULATION with LEFT',
            predicate=lambda current: not current.popup_open)
        returned = camera.menu()
        assert returned['owner'] == 'focalized-ui' and returned['pointer'] == parent['pointer'], returned
        assert returned['cursor'] == parent['cursor'], returned
        assert returned['raw_items'][returned['cursor']]['current_value'] == original, returned
    with _step(guide, 'Continue navigating C1'):
        _press_focalized_ui(camera, 'down', 'The next C1 setting after LEFT')
        assert camera.menu()['cursor'] != parent['cursor']
    _press_focalized_ui(camera, 'up', 'FILM SIMULATION in C1 again')
    try:
        _press_focalized_ui(camera, 'back', 'EDIT/SAVE CUSTOM SETTING after C1')
    except (TimeoutError, AssertionError) as error:
        guide.report['return_session'] = {key: camera.word(camera.symbols[key]) for key in
            ('session_error', 'Focalized_sessionPhase', 'Focalized_sessionAppChoice', 'requested') if key in camera.symbols}
        _record_walk_failure(camera, guide, guide.report, 'C1 BACK', error)
    return dict(returned_with_left=True, value_unchanged=True, navigation_resumed=True)


def _scan_screen(camera, guide, screen_report, page, *, level, parent_path="",
                 last_row=None):
    title = _page_title(page)
    assert page.item_count > 0 and 0 <= page.focused < page.item_count, page
    assert page.focus == FOCUS_SCOPE_ROWS and not page.popup_open, page
    first_focused = int(page.focused)
    visited = set()
    if not screen_report["rows"]:
        screen_report["rows"] = _screen_records(camera, page)
    # ARM32 only publishes a cumulative label count across all layouts.
    try:
        unfit = camera.word('Focal_unfitLabelsLastBuild')
    except KeyError:
        unfit = None
    screen_report['checks_label_fit'] = unfit is not None
    problems = menu_crawl.HealthBaseline(menu_crawl.Health(True, 0, 0, 0)).problems(menu_crawl.Health(
        True, 0, camera.word(_unfit_labels_symbol(camera)), camera.word('FM_FocalRenderer_blankLayerOverflows')))
    assert not problems, (title, problems)

    for _ in range(MAX_ROWS):
        page = _published_snapshot(camera)
        assert _page_title(page) == title, (_page_title(page), title)
        assert page.focus == FOCUS_SCOPE_ROWS, page
        if last_row is None:
            assert page.tab == screen_report["tab_index"], page
        assert not page.popup_open and 0 <= page.focused < page.item_count, page
        row = _app_row(camera, page.focused)
        row_label = _page_text(row.label.utf8)
        row_key = (int(page.focused), row_label)
        if row_key in visited:
            return
        visited.add(row_key)
        row_data = _row_record(row)
        assert row_data == screen_report['rows'][page.focused], (
            title, 'A visited row differs from its opening catalog', page.focused, row_data)
        path = _row_path(title, row_label)
        if parent_path:
            path = f"{parent_path} / {row_label}"
        visit = {"path": path, "page": title, **row_data}
        screen_report["visited_rows"].append(visit)
        drift = _highlight_drift(camera)
        if drift is not None and max(map(abs, drift)) > 1:
            screen_report.setdefault("highlight_drift", []).append(dict(path=path, drift=drift))
        arrow = _stock_arrow(camera, level)
        if arrow is not None and bool(row.opens) != arrow:
            screen_report.setdefault("arrow_mismatches", []).append(
                dict(path=path, drawn=bool(row.opens), stock=arrow))

        if row.disabled:
            visit["inspection"] = "disabled"
        elif row.action_kind == 0 and (row.opens or arrow is False):
            visit["inspection"] = _inspect_choice(camera, guide, page, screen_report, row, path)
        elif row.action_kind == 1 and level == 0:
            visit["inspection"] = "submenu"
            parent_state = _snapshot_state(page)
            parent_page = page
            with _step(guide, f"Open submenu {path}"):
                child = _press_focalized_ui(
                    camera,
                    "ok",
                    f"{path} submenu page frame",
                    predicate=lambda current: not current.popup_open
                    and current.item_count > 0
                    and current.focus == FOCUS_SCOPE_ROWS
                    and _snapshot_state(current) != parent_state,
                    settle=True,
                )
            assert child.depth == page.depth + 1
            assert camera.menu()['screen_kind'] in ('full_page', 'grid')
            if path.endswith('AUTOFOCUS SETTING'):
                assert child.rows_left == 0 and child.rows_width == 720
            child_title = _page_title(child)
            submenu = {
                "path": path,
                "title": child_title,
                "tab_index": int(child.tab),
                "rows": [],
                "visited_rows": [],
                "popups": [],
                "pickers": [],
                "deeper_submenus": [],
            }
            screen_report["submenus"].append(submenu)
            _scan_screen(
                camera,
                guide,
                submenu,
                child,
                level=1,
                parent_path=path,
            )
            submenu["row_count"] = len(submenu["rows"])
            submenu["visited_row_count"] = len(submenu["visited_rows"])
            page = _press_focalized_ui(
                camera,
                "back",
                f"{title} frame after leaving {path}",
                predicate=lambda current: not current.popup_open
                and current.tab == parent_state["tab"]
                and _page_title(current) == title
                and current.item_count > 0,
                settle=True,
            )
            # The app keeps a closed popup's fields until the next popup
            # opens, so only the parent page itself is compared.
            restored = _snapshot_state(page)
            changed = {key: (parent_state[key], restored.get(key)) for key in parent_state
                       if not key.startswith("popup_") and restored.get(key) != parent_state[key]}
            changed.update(menu_crawl.parent_drift(parent_page, page))
            assert not changed, (
                path,
                "BACK did not restore the parent row without changing it",
                changed,
            )
        elif (row.action_kind == 1 and level == 1
              and title == 'EDIT/SAVE CUSTOM SETTING' and page.focused == 0):
            visit['inspection'] = 'custom_setting_film_left'
            screen_report['custom_setting_film_left'] = _custom_setting_film_left(camera, guide)
        elif row.action_kind == 1:
            visit["inspection"] = "deeper_submenu_not_entered"
            screen_report["deeper_submenus"].append(path)
        elif row.action_kind == 0:
            visit["inspection"] = "choice_without_popup"
        elif row.action_kind == 2:
            visit["inspection"] = "editor_not_opened"
        else:
            visit["inspection"] = "handoff_not_opened"

        current_state = _snapshot_state(page)
        if page.item_count == 1 or page.focused == last_row:
            return
        following = _press_focalized_ui(
            camera,
            "down",
            f"{title} next row frame",
            predicate=lambda current: not current.popup_open,
        )
        if last_row is None and following.tab != screen_report["tab_index"]:
            following = _press_focalized_ui(
                camera,
                "up",
                f"{title} final row frame",
                predicate=lambda current: current.tab
                == screen_report["tab_index"]
                and current.focus == FOCUS_SCOPE_ROWS
                and not current.popup_open
                and _page_title(current) == title,
                settle=True,
            )
            return
        if int(following.focused) == first_focused:
            return
        assert _snapshot_state(following) != current_state, (
            title,
            "native DOWN did not change the selected row",
        )
        page = following

    raise AssertionError(f"{title} exceeded the {MAX_ROWS}-row safety limit")


def _start_menu(camera, guide):
    display = camera.focalized_ui_display
    with _step(guide, "Press MENU to open SHOOTING MENU"):
        camera._wait_menu(lambda state: state["navigation"]["ready"]
            and not state["ui"]["busy"] and not state["ui"]["pending"])
        _press_camera_contact(camera, "menu")
        page = _wait_focalized_ui_page(
            camera,
            "the SHOOTING MENU root frame",
            lambda current: _page_title(current) == "SHOOTING MENU"
            and current.item_count > 0,
        )
        _assert_my_menu_tab(camera, page, TAB_COUNT)
        assert page.tab == 0 and not page.popup_open, page
        page = _press_focalized_ui(
            camera,
            "left",
            "SHOOTING MENU tab rail frame",
            predicate=lambda current: current.focus == FOCUS_SCOPE_TABS,
            settle=True,
        )
        assert page.tab == 0 and page.focus == FOCUS_SCOPE_TABS, page
    return page


def _iso_current(camera):
    from emulator.testbed.guest_calls import guest_call
    return guest_call(camera.board, camera.symbols['ui_read_available_iso_profile_code'],
                      camera.word('ui_input_settings'))


def _iso_stock_choices(camera, pointer):
    """Expected order, captions, availability and children from live stock tables."""
    import struct
    from emulator.testbed.guest_calls import guest_call
    from emulator.viewer.stock_menu import descriptor
    references = camera._menu_references()
    layout = camera.catalog.menu_layout
    node = descriptor(camera.board.read_memory, pointer, layout,
                      root_count=camera.catalog.data['menus']['root_count'])
    result = []
    for row in node['raw_items']:
        status = guest_call(camera.board, camera.symbols['ui_setting_availability'],
                            node['setting_id'], row['value'])
        # Stock numeric-field tables list their entire range. Other lists
        # omit hidden entries. Read runtime tables so merged choices count too.
        if status == 3 and node['type_code'] != 5:
            continue
        record = struct.unpack('<' + 'I' * layout.caption_words, camera.board.read_memory(
            node['handlers_pointer'] + row['index'] * layout.caption_words * 4,
            layout.caption_words * 4))
        first, second = record[:2]
        label = references.resources.text(second or first)[0]
        result.append(dict(key=row['value'], label=label, disabled=status >= 2,
                           child=row['child_pointer']))
    return result


def _iso_assert_list(camera, pointer):
    menu = camera.menu()
    assert menu['owner'] == 'focalized-ui' and menu['pointer'] == pointer, menu
    page = _published_snapshot(camera)
    assert page.popup_open
    expected = _iso_stock_choices(camera, pointer)
    assert [row['value'] for row in menu['raw_items']] == [row['key'] for row in expected], (menu, expected)
    assert page.popup_count == len(expected)
    for index, option in enumerate(expected):
        row = _app_row(camera, index, option=True)
        assert _page_text(row.label.utf8) == option['label'], (index, option, _row_record(row))
        assert bool(row.disabled) == option['disabled'], (index, option)
        assert not row.opens, (index, option, _row_record(row))
    return expected


def _iso_select(camera, key):
    menu = camera.menu()
    keys = [row['value'] for row in menu['raw_items']]
    target = keys.index(key)
    page = _published_snapshot(camera)
    for _ in keys:
        if page.popup_focused == target:
            return
        page = _press_focalized_ui(camera, 'up' if target < page.popup_focused else 'down',
                                  'the ISO option', settle=True)
    raise AssertionError(('ISO option unreachable', key, page.popup_focused))


def _unfit_labels_symbol(camera):
    """The current screen's unfit label count where the renderer keeps one (XP4 bodies);
    elsewhere the renderer's running count, which a crawl keeps at zero."""
    last = 'Focal_unfitLabelsLastBuild'
    return last if last in camera.symbols else 'FM_FocalRenderer_unfitLabels'


# The ISO AUTO columns node: stock bodies whose AUTO profiles are not one table of columns
# (the X-E2) do not locate it, and have no such page to walk.
ISO_COLUMNS = 'ui_isoauto_columns_menu_node'


def _iso_start(camera, guide):
    from .confirmations import _observe
    from .hero import _selected_row
    handoffs = _observe(camera, 'Focalized_sessionStockBeginHandoff')
    page = _start_menu(camera, guide)
    with _step(guide, 'Select ISO'):
        page = _press_focalized_ui(camera, 'right', 'the shooting rows',
            predicate=lambda page: page.focus == FOCUS_SCOPE_ROWS, settle=True)
        for _ in range(page.item_count):
            if _selected_row(page) == 'ISO':
                break
            page = _press_focalized_ui(camera, 'down', 'the next shooting row', settle=True)
        assert _selected_row(page) == 'ISO'
        row = _app_row(camera, page.focused)
        assert row.action_kind == MenuActionKind.CHOICE and row.opens
    pointer = camera.symbols['ui_isoauto_columns_menu_node']
    return pointer, handoffs


def _iso_open(camera, guide, pointer):
    _press_focalized_ui(camera, 'ok', 'Focal ISO choices',
                       predicate=lambda page: page.popup_open, settle=True)
    choices = _iso_assert_list(camera, pointer)
    with _step(guide, 'ISO'):
        assert camera.menu()['owner'] == 'focalized-ui'
    return choices


def _iso_apply(camera, guide, pointer, option, *, activate='ok'):
    from .hero import _selected_row
    with _step(guide, 'Choose ' + option['label']):
        _iso_select(camera, option['key'])
    _press_focalized_ui(camera, activate, 'the applied ISO choice',
                       predicate=lambda page: not page.popup_open, settle=True)
    assert _iso_current(camera) == option['key']
    if option['child']:
        with _step(guide, option['label']):
            menu = camera.menu()
            assert menu['owner'] == 'focalized-ui' and menu['pointer'] == option['child'], menu
            assert _published_snapshot(camera).item_count == 3
            assert _page_title(_published_snapshot(camera)) == option['label']
        _press_focalized_ui(camera, 'back', 'Focal ISO choices after AUTO settings',
                           predicate=lambda page: page.popup_open, settle=True)
        _iso_assert_list(camera, pointer)
        assert camera.menu()['selected_item']['value'] == option['key']
        _press_focalized_ui(camera, 'back', 'ISO in SHOOTING MENU',
                           predicate=lambda page: not page.popup_open, settle=True)
    page = _published_snapshot(camera)
    assert _page_title(page) == 'SHOOTING MENU' and _selected_row(page) == 'ISO'
    assert _iso_current(camera) == option['key']


def _check_iso_choices(camera, guide, part):
    pointer, handoffs = _iso_start(camera, guide)
    original = _iso_current(camera)
    choices = _iso_open(camera, guide, pointer)
    allowed = [option for option in choices if not option['disabled']]
    with _step(guide, 'Cancel a different ISO selection'):
        _iso_select(camera, next(option['key'] for option in allowed if option['key'] != original))
        _press_focalized_ui(camera, 'back', 'ISO after cancel',
                           predicate=lambda page: not page.popup_open, settle=True)
        assert _iso_current(camera) == original
    selected = allowed[len(allowed) * part // 4:len(allowed) * (part + 1) // 4]
    assert selected
    for option in selected:
        _iso_open(camera, guide, pointer)
        _iso_apply(camera, guide, pointer, option)
        with _step(guide, 'Applied ISO ' + option['label']):
            assert _iso_current(camera) == option['key']
    _iso_open(camera, guide, pointer)
    _iso_apply(camera, guide, pointer, next(option for option in choices if option['key'] == original))
    assert not handoffs, handoffs
    guide.report['iso_choices'] = dict(original=original, choices=choices,
        canceled_unchanged=True, applied=[option['key'] for option in selected], restored=original)


def _iso_choices(part):
    @needs_stock(ISO_COLUMNS)
    @walkthrough(f'Cancel and apply Focal ISO choices, part {part + 1}',
                 role='test', feature='focalized_ui')
    def check(camera, guide):
        _check_iso_choices(camera, guide, part)
    check.walkthrough_factory = True
    return check


iso_choices_1 = _iso_choices(0)
iso_choices_2 = _iso_choices(1)
iso_choices_3 = _iso_choices(2)
iso_choices_4 = _iso_choices(3)


@needs_stock(ISO_COLUMNS)
@walkthrough('RIGHT applies and opens every AUTO profile in Focal',
             role='test', feature='focalized_ui')
def iso_auto_right(camera, guide):
    pointer, handoffs = _iso_start(camera, guide)
    original = _iso_current(camera)
    choices = _iso_open(camera, guide, pointer)
    profiles = [option for option in choices if option['child'] and not option['disabled']]
    assert len(profiles) == 3
    for index, option in enumerate(profiles):
        if index:
            _iso_open(camera, guide, pointer)
        _iso_apply(camera, guide, pointer, option, activate='right')
    _iso_open(camera, guide, pointer)
    _iso_apply(camera, guide, pointer, next(option for option in choices if option['key'] == original))
    assert not handoffs, handoffs
    guide.report['iso_auto_right'] = dict(applied=[option['key'] for option in profiles])


def _check_iso_profile(camera, guide, profile, setting, part):
    from .hero import _setting_value
    pointer, handoffs = _iso_start(camera, guide)
    choices = _iso_open(camera, guide, pointer)
    profiles = [option for option in choices if option['child'] and not option['disabled']]
    assert len(profiles) == 3
    option = profiles[profile]
    _iso_select(camera, option['key'])
    _press_focalized_ui(camera, 'ok', 'AUTO profile settings',
                       predicate=lambda page: not page.popup_open, settle=True)
    assert _iso_current(camera) == option['key']
    menu = camera.menu()
    assert menu['pointer'] == option['child'] and menu['owner'] == 'focalized-ui'
    assert _page_title(_published_snapshot(camera)) == option['label']
    rows = camera._menu_references().stock.nodes[option['child']]['rows']
    assert len(rows) == 3
    row = rows[setting]
    for _ in range(setting):
        _press_focalized_ui(camera, 'down', 'the AUTO profile setting', settle=True)
    with _step(guide, option['label']):
        assert _published_snapshot(camera).item_count == 3
    _press_focalized_ui(camera, 'ok', 'the AUTO profile setting choices',
                       predicate=lambda page: page.popup_open, settle=True)
    expected = _iso_assert_list(camera, row['child'])
    setting_id = camera._menu_references().stock.nodes[row['child']]['setting']
    original = _setting_value(camera, setting_id)
    allowed = [value for value in expected if not value['disabled']]
    different = next(value for value in allowed if value['key'] != original)
    _iso_select(camera, different['key'])
    _press_focalized_ui(camera, 'back', 'AUTO profile after cancel',
                       predicate=lambda page: not page.popup_open, settle=True)
    assert _setting_value(camera, setting_id) == original
    applied = allowed[len(allowed) * part // 2:len(allowed) * (part + 1) // 2]
    assert applied
    for value in [*applied, next(value for value in expected if value['key'] == original)]:
        _press_focalized_ui(camera, 'ok', 'AUTO profile value list',
                           predicate=lambda page: page.popup_open, settle=True)
        _iso_assert_list(camera, row['child'])
        _iso_select(camera, value['key'])
        _press_focalized_ui(camera, 'ok', 'the applied AUTO profile value',
                           predicate=lambda page: not page.popup_open, settle=True)
        assert _setting_value(camera, setting_id) == value['key']
        assert _iso_current(camera) == option['key']
        with _step(guide, option['label'] + ': ' + value['label']):
            assert camera.menu()['pointer'] == option['child']
    _press_focalized_ui(camera, 'back', 'ISO list after AUTO profile',
                       predicate=lambda page: page.popup_open, settle=True)
    _iso_assert_list(camera, pointer)
    assert camera.menu()['selected_item']['value'] == option['key']
    _press_focalized_ui(camera, 'back', 'the shooting menu',
                       predicate=lambda page: not page.popup_open, settle=True)
    assert not handoffs, handoffs
    guide.report['iso_profile'] = dict(profile=option['key'], setting=setting_id,
        choices=expected, applied=[value['key'] for value in applied], restored=original)


def _iso_profile(profile, setting, part):
    @needs_stock(ISO_COLUMNS)
    @walkthrough(f'Focal AUTO{profile + 1} setting {setting + 1}, part {part + 1}',
                 role='test', feature='focalized_ui')
    def check(camera, guide):
        _check_iso_profile(camera, guide, profile, setting, part)
    check.walkthrough_factory = True
    return check


iso_auto1_default_1 = _iso_profile(0, 0, 0)
iso_auto1_default_2 = _iso_profile(0, 0, 1)
iso_auto1_max_1 = _iso_profile(0, 1, 0)
iso_auto1_max_2 = _iso_profile(0, 1, 1)
iso_auto1_shutter_1 = _iso_profile(0, 2, 0)
iso_auto1_shutter_2 = _iso_profile(0, 2, 1)
iso_auto2_default_1 = _iso_profile(1, 0, 0)
iso_auto2_default_2 = _iso_profile(1, 0, 1)
iso_auto2_max_1 = _iso_profile(1, 1, 0)
iso_auto2_max_2 = _iso_profile(1, 1, 1)
iso_auto2_shutter_1 = _iso_profile(1, 2, 0)
iso_auto2_shutter_2 = _iso_profile(1, 2, 1)
iso_auto3_default_1 = _iso_profile(2, 0, 0)
iso_auto3_default_2 = _iso_profile(2, 0, 1)
iso_auto3_max_1 = _iso_profile(2, 1, 0)
iso_auto3_max_2 = _iso_profile(2, 1, 1)
iso_auto3_shutter_1 = _iso_profile(2, 2, 0)
iso_auto3_shutter_2 = _iso_profile(2, 2, 1)


def _select_tab(camera, guide, target):
    assert 0 <= target < TAB_COUNT, target
    page = _start_menu(camera, guide)

    if target < SHOOTING_TABS:
        label = f"SHOOTING MENU tab {target + 1}"
        title = "SHOOTING MENU"
        with _step(guide, f"Choose {label}"):
            while page.tab != target:
                if page.focus != FOCUS_SCOPE_TABS:
                    page = _press_focalized_ui(
                        camera, "left", "Focalized UI tab rail frame",
                        predicate=lambda current: current.focus == FOCUS_SCOPE_TABS,
                        settle=True,
                    )
                previous_tab = page.tab
                page = _press_focalized_ui(
                    camera,
                    "down",
                    f"Focalized UI tab {target + 1} selection frame",
                    predicate=lambda current: current.focus == FOCUS_SCOPE_TABS
                    and current.tab != previous_tab,
                    settle=True,
                )
            assert page.tab == target, page

        with _step(guide, f"Open {label}"):
            if page.focus != FOCUS_SCOPE_TABS:
                page = _press_focalized_ui(
                    camera, "left", "Focalized UI tab rail frame",
                    predicate=lambda current: current.focus == FOCUS_SCOPE_TABS,
                    settle=True,
                )
            page = _press_focalized_ui(
                camera,
                "right",
                f"{title} tab {target + 1} page frame",
                predicate=lambda current: current.tab == target
                and current.focus == FOCUS_SCOPE_ROWS
                and current.item_count > 0
                and _page_title(current) == title,
                settle=True,
            )
    else:
        setup_page = target - SHOOTING_TABS + 1
        label = f"SET-UP page {setup_page}"
        title = "SET-UP"
        with _step(guide, f"Choose {label}"):
            while page.tab != target:
                if page.focus != FOCUS_SCOPE_TABS:
                    page = _press_focalized_ui(
                        camera, "left", "SET-UP tab rail frame",
                        predicate=lambda current: current.focus == FOCUS_SCOPE_TABS,
                        settle=True,
                    )
                previous_tab = page.tab
                page = _press_focalized_ui(
                    camera,
                    "down",
                    f"SET-UP page {setup_page} selection frame",
                    predicate=lambda current: current.focus == FOCUS_SCOPE_TABS
                    and current.tab != previous_tab,
                    settle=True,
                )
            assert page.tab == target, page
        assert _page_title(page) == title, _page_title(page)
        open_error = None
        with _step(guide, f"Open {label}"):
            if page.focus != FOCUS_SCOPE_TABS:
                page = _press_focalized_ui(
                    camera, "left", "SET-UP tab rail frame",
                    predicate=lambda current: current.focus == FOCUS_SCOPE_TABS,
                    settle=True,
                )
            try:
                page = _press_focalized_ui(
                    camera,
                    "right",
                    f"{label} list page frame",
                    predicate=lambda current: current.tab == target
                    and current.focus == FOCUS_SCOPE_ROWS
                    and _page_title(current) == title,
                    settle=True,
                )
            except TimeoutError as error:
                open_error = str(error)
                camera._input_packet = None
                page = _app_snapshot(camera)

        if open_error is not None:
            if (page is None or page.tab != target or
                    page.focus != FOCUS_SCOPE_ROWS
                    or _page_title(page) != title or page.item_count == 0
                    or not 0 <= page.focused < page.item_count):
                _fail_setup_page(
                    guide,
                    label,
                    target,
                    page,
                    "RIGHT did not publish a usable SET-UP list frame: " + open_error,
                )
        if (page is None or page.tab != target or
                page.focus != FOCUS_SCOPE_ROWS
                or _page_title(page) != title):
            _fail_setup_page(
                guide,
                label,
                target,
                page,
                "RIGHT did not open the selected SET-UP page",
            )
    if page.item_count == 0:
        _fail_setup_page(
            guide,
            label,
            target,
            page,
            "SET-UP page contains no rows after RIGHT",
        )

    assert page.tab == target and page.focus == FOCUS_SCOPE_ROWS, page
    assert _page_title(page) == title, _page_title(page)
    assert 0 <= page.focused < page.item_count, (page.focused, page.item_count)
    return page, title


def _walk_tab(camera, guide, target, *, sections=None):
    page, title = _select_tab(camera, guide, target)
    label = (
        f"SHOOTING MENU tab {target + 1}"
        if target < SHOOTING_TABS
        else f"SET-UP page {target - SHOOTING_TABS + 1}"
    )
    assert 0 <= page.focused < page.item_count, (page.focused, page.item_count)
    summary = {
        "tab": label,
        "page_title": title,
        "tab_index": int(page.tab),
        "content_available": True,
        "rows": [],
        "visited_rows": [],
        "popups": [],
        "pickers": [],
        "submenus": [],
        "deeper_submenus": [],
        "failures": [],
    }
    guide.report["menu_walk"] = summary
    if sections:
        from .hero import _enter_focalized_ui_tab, _move_to_row, _move_to_tab
        from .shooting_menu import _dial_to

        first_heading, next_heading = sections
        summary["rows"] = _screen_records(camera, page)
        catalog = summary["rows"]
        problems = _page_row_problems(catalog)
        assert not problems, (title, "Page with duplicate, mis-spaced or iconless rows", problems)
        first = next(i for i, row in enumerate(catalog) if row["label"] == first_heading)
        end = next((i for i, row in enumerate(catalog) if i > first and row["label"] == next_heading),
                   len(catalog))
        selected = [i for i in range(first, end) if not catalog[i]["disabled"]]
        selectable = tuple(row["label"] for row in catalog if not row["disabled"])
        first_tab = next(index for index, tab in enumerate(_rail_tabs(camera)[:SHOOTING_TABS])
                         if tab.first_row <= selected[0] < tab.first_row + tab.row_count)
        if first_tab != page.tab:
            _press_focalized_ui(camera, 'left', 'the shooting tab rail', settle=True)
            _move_to_tab(camera, title, first_tab)
            page = _enter_focalized_ui_tab(camera, first_tab, title)
        first_label = catalog[selected[0]]['label']
        if camera.catalog.entry['id'] == 'xe2-411':
            page = _move_to_row(camera, title, first_label)
        else:
            page = _dial_to(camera, page, selectable, first_label, settle=True)
        _scan_screen(camera, guide, summary, page, level=0, last_row=selected[-1])
        summary["rows"] = catalog[first:end]
    else:
        _scan_screen(camera, guide, summary, page, level=0)
    summary["row_count"] = len(summary["rows"])
    summary["visited_row_count"] = len(summary["visited_rows"])
    summary["popup_count"] = len(summary["popups"]) + sum(
        len(submenu["popups"]) for submenu in summary["submenus"]
    )
    summary["popup_option_count"] = sum(
        popup["option_count"] for popup in summary["popups"]
    ) + sum(
        popup["option_count"]
        for submenu in summary["submenus"]
        for popup in submenu["popups"]
    )
    pickers = [picker for screen in (summary, *summary['submenus'])
               for picker in screen['pickers']]
    summary['picker_count'] = len(pickers)
    summary['picker_option_count'] = sum(picker['option_count'] for picker in pickers)
    summary["submenu_count"] = len(summary["submenus"])
    summary["submenu_row_count"] = sum(
        submenu["row_count"] for submenu in summary["submenus"]
    )
    summary["total_row_count"] = summary["row_count"] + summary["submenu_row_count"]
    summary["deeper_submenu_count"] = sum(
        len(submenu["deeper_submenus"]) for submenu in summary["submenus"]
    )
    return _finish_summary(summary)


def _run_tab(camera, guide, target, *, sections=None):
    with _require_stock_cursor_inactive(camera):
        summary = _walk_tab(camera, guide, target, sections=sections)
    assert summary["tab_index"] == target, summary
    assert summary["content_available"] and summary["row_count"] > 0, summary
    assert not summary["failures"], summary


@walkthrough("Walk IMAGE QUALITY and EXPOSURE", role="test", feature="focalized_ui")
def shooting_exposure(camera, guide):
    icons = record_problems(camera)
    assert not icons, ('Added Fn or Q choices with no icon or another choice\'s', icons)
    _run_tab(camera, guide, 0, sections=('IMAGE QUALITY', 'IMAGE PROCESSING'))


@walkthrough("Walk IMAGE PROCESSING", role="test", feature="focalized_ui")
def shooting_processing(camera, guide):
    _run_tab(camera, guide, 0, sections=('IMAGE PROCESSING', 'IMAGE EFFECTS'))


@walkthrough("Walk IMAGE EFFECTS", role="test", feature="focalized_ui")
def shooting_effects(camera, guide):
    _run_tab(camera, guide, 0, sections=('IMAGE EFFECTS', 'AF/MF SETTING'))


@walkthrough("Walk AF/MF SETTING and LENS SETTING", role="test", feature="focalized_ui")
def shooting_focus(camera, guide):
    _run_tab(camera, guide, 0, sections=('AF/MF SETTING', 'SHOOTING SETTING'))


@walkthrough("Walk SHOOTING, FLASH and MOVIE SETTING", role="test", feature="focalized_ui")
def shooting_capture(camera, guide):
    _run_tab(camera, guide, 0, sections=('SHOOTING SETTING', None))


@walkthrough("Walk SET-UP page 1", role="test", feature="focalized_ui")
def setup_tab_1(camera, guide):
    _run_tab(camera, guide, SHOOTING_TABS)


@walkthrough("Walk SET-UP page 2", role="test", feature="focalized_ui")
def setup_tab_2(camera, guide):
    _run_tab(camera, guide, SHOOTING_TABS + 1)


@walkthrough("Walk SET-UP page 3", role="test", feature="focalized_ui")
def setup_tab_3(camera, guide):
    _run_tab(camera, guide, SHOOTING_TABS + 2)


@walkthrough('Track every shooting section with the D-pad', role='test', feature='focalized_ui')
def shooting_sections(camera, guide):
    page = _start_menu(camera, guide)
    page = _press_focalized_ui(camera, 'right', 'Shooting list', settle=True)
    seen = set()
    with _step(guide, 'Move through every shooting row'):
        for _ in range(page.item_count):
            _assert_section(camera, page)
            seen.add(int(page.tab))
            if page.focused == page.item_count - 1:
                break
            page = _press_focalized_ui(camera, 'down', 'Next shooting row', settle=True)
        assert seen == set(range(SHOOTING_TABS)), seen
    guide.report['section_tracking'] = dict(sections=sorted(seen), bottom_tab=int(page.tab))


@walkthrough('Track both shooting scroll limits with touch', role='test', feature='focalized_ui')
@needs_capability('touchscreen')
def shooting_scroll_limits(camera, guide):
    from .hero import _wait_touch_page
    from tools.walkthroughs.touch import touch_drag, touch_up
    _start_menu(camera,guide)
    _press_focalized_ui(camera,'right','Shooting list',settle=True)
    for start, points, final, bottom in (
        ((360, 400), [(360, y) for y in (320, 180, 80)], (360, 80), True),
        ((360, 80), [(360, y) for y in (180, 320, 400)], (360, 400), False),
    ):
        with _step(guide, 'Fling to the bottom' if bottom else 'Fling to the top'):
            touch_drag(camera, start, points, interval=.015)
            touch_up(camera, final)
            page = _wait_touch_page(camera, 'Root scroll limit', lambda p:
                p.depth == 1 and (p.first_visible + p.visible_count == p.item_count
                                 if bottom else p.first_visible == 0))
            _assert_section(camera, page)
            assert page.tab == (SHOOTING_TABS - 1 if bottom else 0), page.tab


@walkthrough('Switch shooting and SET-UP roots without a stock frame', role='test', feature='focalized_ui')
def foreign_roots(camera, guide):
    page = _start_menu(camera, guide)
    visits = []
    for target in (5, 6, 7, 4, 0):
        with _step(guide, f'Open tab {target + 1} entirely in GL'):
            while page.tab != target:
                if page.focus != FOCUS_SCOPE_TABS:
                    page = _press_focalized_ui(camera, 'left', 'Tab rail', settle=True)
                up, down = (page.tab-target) % page.tab_count, (target-page.tab) % page.tab_count
                key = 'down' if target == SHOOTING_TABS else 'up' if up < down else 'down'
                page = _press_focalized_ui(camera, key,
                    'Select root tab', settle=True)
            if page.focus != FOCUS_SCOPE_TABS:
                page = _press_focalized_ui(camera, 'left', 'Selected tab rail', settle=True)
            expected = camera.symbols['ui_setup_menu_node' if target >= SHOOTING_TABS else 'ui_shooting_menu_node']
            page = _press_focalized_ui(camera, 'right', 'Reloaded GL root', settle=True,
                predicate=lambda p: p.tab == target and p.focus == FOCUS_SCOPE_ROWS
                and (d := camera.focalized_ui_menu.describe(camera.board)) is not None
                and d.node == expected)
            _assert_section(camera, page)
            visits.append(dict(tab=target, root=expected))
    guide.report['foreign_roots'] = visits


def _exposure_heading(shutter, aperture, mode):
    # The exposure mode is the auto lever, the shutter dial and the aperture ring together.
    @walkthrough(f'Show the stock exposure heading in {mode}', role='test', feature='focalized_ui')
    @needs_capability('control:auto_mode_selector_lever', 'control:aperture_ring')
    def check(camera, guide):
        camera.return_to_shooting()
        with _step(guide, f'Set {mode} with the shutter dial and aperture ring'):
            camera.set_control_position('auto_mode_selector_lever', 'manual',
                lambda: camera.word('ui_input_settings') in (33, 34, 35, 36))
            camera.set_control_position('shutter_speed_dial', shutter,
                lambda: camera.word('ui_input_settings') in ((33,35) if shutter == 'A' else (34,36)))
            expected = {'P':33, 'S':34, 'A':35, 'M':36}[mode]
            camera.set_control_position('aperture_ring', aperture,
                lambda: camera.word('ui_input_settings') == expected)
            camera.wait_until(lambda: camera.word(camera.word('ov48_ui')) == expected,
                'native overlay exposure mode', seconds=15)
        _start_menu(camera, guide)
        guide.report['exposure_heading'] = _assert_shooting_heading(camera)
    check.walkthrough_factory = True
    return check


heading_program = _exposure_heading('A', 'A', 'P')
heading_shutter = _exposure_heading('250', 'A', 'S')
heading_aperture = _exposure_heading('A', '8', 'A')
heading_manual = _exposure_heading('250', '8', 'M')

PLAYBACK_TABS = 3
PLAYBACK_TAB_COUNT = PLAYBACK_TABS + SETUP_TABS
PLAYBACK_SETUP_MODE = 6
PLAYBACK_ICONS = {
    "WIRELESS COMMUNICATION": 0xF250, "RAW CONVERSION": 0xF135,
    "ERASE": 0xF0A6, "CROP": 0xF0B4, "RESIZE": 0xF0B6,
    "PROTECT": 0xF0B1, "IMAGE ROTATE": 0xF0B7,
    "RED EYE REMOVAL": 0xF19C, "SLIDE SHOW": 0xF0AD,
}


def _assert_playback_rows(camera, page):
    """Check published row identities against the immutable menu catalog."""
    menu = camera.menu()
    stock = camera._menu_references().stock
    root = stock.roots[0x37]
    assert menu['pointer'] == root and menu['screen_kind'] == 'list'
    expected = {row['key']: row['child'] for row in stock.nodes[root]['rows']}
    actual = {row['value']: row['child_pointer'] for row in menu['raw_items']}
    rows = _screen_rows(camera, page)
    # A row GL runs itself (RED EYE REMOVAL's direct confirmation since
    # 6fc632d3e6) publishes no stock child; every other row publishes stock's.
    commands = {item['value'] for item, row in zip(menu['raw_items'], rows)
                if row.action_kind == MenuActionKind.COMMAND}
    assert actual and all(expected.get(key) == child or (key in commands and not child)
                          for key, child in actual.items()), (actual, expected, commands)
    for row in rows:
        label = _page_text(row.label.utf8)
        if label in PLAYBACK_ICONS:
            assert row.icon_glyph == PLAYBACK_ICONS[label], (label, row.icon_glyph)
    assert set(PLAYBACK_ICONS) <= {_page_text(row.label.utf8) for row in rows}
    return [_row_record(row) for row in rows]


def _assert_my_menu_tab(camera, page, stock_tabs, *, shooting=True):
    """Match the rail's optional MY MENU tab to the linked declaration: beside
    the SHOOTING MENU, so never in playback (FM_MyMenu_pageStatus)."""
    my_menu = camera.inventory.tree_nodes_by_name.get("my_menu") if shooting else None
    expected = stock_tabs + (my_menu is not None)
    assert page.tab_count == expected, (page.tab_count, expected)
    tabs = _rail_tabs(camera)
    assert len(tabs) == expected, tabs
    if my_menu is not None:
        seen = camera.focalized_ui_menu.observed(camera.board)
        assert seen is not None and seen.tabs[stock_tabs] == my_menu["id"], tabs[-1]
    return tabs[:stock_tabs]


def _assert_playback_rail(camera, page):
    import re
    from pathlib import Path

    tabs = _assert_my_menu_tab(camera, page, PLAYBACK_TAB_COUNT, shooting=False)
    catalog = (Path(__file__).resolve().parents[2] /
               "lib/icons/tab_icons.generated.c").read_text()
    icons = {int(vector, 16): (kind, int(number)) for vector, kind, number in
             re.findall(r"\{(0x[0-9a-f]+)u, X70_ICON_(\w+), (\d+)\}", catalog)}
    assert [icons[tab.tab_vector] for tab in tabs] == [
        (kind, number) for kind in ("PLAYBACK", "WRENCH") for number in range(1, 4)]
    assert [tab.badge_color for tab in tabs] == [0x156647FF] * 3 + [0] * 3


def _playback_tab(camera, guide, target):
    from .hero import _move_to_tab

    page = _published_snapshot(camera)
    title = "PLAYBACK MENU" if target < PLAYBACK_TABS else "SET-UP"
    with _step(guide, f"Open {title} tab {target % 3 + 1}"):
        if page.focus != FOCUS_SCOPE_TABS:
            _press_focalized_ui(camera, "left", "Playback tab rail",
                         predicate=lambda current: current.focus == FOCUS_SCOPE_TABS,
                         settle=True)
        page = _move_to_tab(camera, _page_title(_published_snapshot(camera)), target)
        if page.focus != FOCUS_SCOPE_TABS:
            _press_focalized_ui(camera, "left", "Playback tab rail before entering rows",
                         predicate=lambda current: current.focus == FOCUS_SCOPE_TABS,
                         settle=True)
        camera.press("right", navigation=True, capture=False)
        page = _wait_focalized_ui_page(camera, f"{title} list", lambda current:
            current.tab == target and current.focus == FOCUS_SCOPE_ROWS
            and _page_title(current) == title and current.item_count > 0
            and not camera.word(camera.symbols["FM_FocalHost_animationRunning"]))
        assert page.depth == 1
        _assert_playback_rail(camera, page)
    return page


def _playback_erase(camera, guide):
    from .hero import _move_to_row

    page = _move_to_row(camera, "PLAYBACK MENU", "ERASE")
    with _step(guide, "Open ERASE with BACK first"):
        page = _press_focalized_ui(camera, "ok", "ERASE choices", predicate=lambda current:
            current.popup_open and current.popup_count == 4, settle=True)
        options = [_app_row(camera, index, option=True) for index in range(4)]
        assert [_page_text(row.label.utf8) for row in options] == [
            "BACK", "FRAME", "SELECTED FRAMES", "ALL FRAMES"]
        assert options[0].icon_glyph == 0xF0A8
        assert not any(row.disabled for row in options)
        # Stock's popup of operations draws no arrow.
        assert not any(row.opens for row in options)
        assert page.popup_focused == 0 and page.popup_current == -1
        assert page.depth == 1 and _page_title(page) == "PLAYBACK MENU"
    return page


def _playback_erase_parent(camera, page):
    """Wait for ERASE's parent, including the menu description's root."""
    description = camera.focalized_ui_menu.describe(camera.board)
    return (not page.popup_open and _page_title(page) == 'PLAYBACK MENU'
            and _page_text(page.focused_label.utf8) == 'ERASE'
            and description is not None and description.node == camera._menu_references().stock.roots[0x37]
            and description.cursor == page.focused)


@still_capture_inputs
@walkthrough("Walk playback menu and ERASE", role="test", feature="focalized_ui")
def playback(camera, guide):
    from PIL import Image
    from io import BytesIO

    from .raw_conversion import _prepare_lensless_still_capture

    with _step(guide, "Take a photo and enter playback"):
        if camera.catalog.entry['id'] == 'xe2-411':
            with _require_stock_cursor_inactive(camera):
                _press_camera_contact(camera, 'menu')
                page = _wait_focalized_ui_page(camera, 'Shooting menu', lambda current: current.depth == 1)
                _prepare_lensless_still_capture(camera, page)
                camera.return_to_shooting()
        photo = camera.take_photo()
        camera.enter_playback(photo)
    with _require_stock_cursor_inactive(camera) as cursor_free:
        with _step(guide, "Press MENU to open PLAYBACK MENU"):
            camera.press("menu", navigation=True, capture=False)
            page = _wait_focalized_ui_page(camera, "PLAYBACK MENU root", lambda current:
                _page_title(current) == "PLAYBACK MENU" and current.item_count > 0, settle=True)
            assert page.tab == 0
            _assert_playback_rail(camera, page)
            rows = _assert_playback_rows(camera, page)
            pixels = Image.open(BytesIO(camera.capture().png())).convert("RGB")
            badge = pixels.crop((113, 12, 150, 35))
            green = sum(g > 100 and g > r + 45 and g > b + 25
                        for r, g, b in badge.get_flattened_data())
            assert green >= 40, (green, pixels.getpixel((118, 24)))
        for target in range(PLAYBACK_TAB_COUNT):
            _playback_tab(camera, guide, target)
            if cursor_free:
                mode = (PLAYBACK_SETUP_MODE if target >= PLAYBACK_TABS
                        else camera.catalog.modes['play'])
                camera.wait_until(lambda: camera.render_probe()['ui_mode'] == mode,
                                  "native mode follows the Playback menu tab",
                                  seconds=5, track_frames=False)
        page = _playback_tab(camera, guide, 0)
        if cursor_free:
            camera.wait_until(lambda: camera.render_probe()['ui_mode'] == camera.catalog.modes['play'],
                              "native mode returns to Playback", seconds=5, track_frames=False)
        _assert_playback_rows(camera, page)
        _playback_erase(camera, guide)
        with _step(guide, "Choose ERASE's BACK row"):
            page = _press_focalized_ui(camera, "ok", "Playback root after BACK option",
                predicate=lambda current: _playback_erase_parent(camera, current), settle=True)
            assert _page_text(page.focused_label.utf8) == "ERASE"
        _playback_erase(camera, guide)
        with _step(guide, "Press DISP/BACK to close ERASE"):
            page = _press_focalized_ui(camera, "back", "Playback root after DISP/BACK",
                predicate=lambda current: _playback_erase_parent(camera, current), settle=True)
            assert _page_text(page.focused_label.utf8) == "ERASE"
        with _step(guide, "Press BACK to leave PLAYBACK MENU"):
            camera.press("back", navigation=True, capture=False)
            camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board)
                and not camera.focalized_ui_display.owns_display(camera.board),
                "stock playback after Focalized UI closes", seconds=15, track_frames=False)
    guide.report["playback_menu"] = {"tabs": PLAYBACK_TAB_COUNT, "rows": rows,
        "mode_box_rgb": [21, 102, 71], "erase_options": [
            "BACK", "FRAME", "SELECTED FRAMES", "ALL FRAMES"]}


@walkthrough("Review each GL erase screen", role="test", feature="focalized_ui")
def playback_erase_screens(camera, guide):
    declare_lens(camera)
    with _step(guide, "Take a photo and enter playback"):
        photo = take_photo(camera)
        camera.enter_playback(photo)
    # FRAME and SELECTED FRAMES open GL's frame screen; as from stock's own
    # frame screens, BACK closes the menu for playback. Nothing is deleted.
    # ALL FRAMES is stock's own dialog (confirmations.erase_all).
    for option, label in ((1, "FRAME"), (2, "SELECTED FRAMES")):
        camera.press("menu", navigation=True, capture=False)
        _wait_focalized_ui_page(camera, "PLAYBACK MENU root", lambda current:
            _page_title(current) == "PLAYBACK MENU" and current.item_count > 0)
        page = _playback_erase(camera, guide)
        with _step(guide, f"Choose {label} and review its screen"):
            for _ in range(option):
                page = _press_focalized_ui(camera, "down", f"ERASE option {label}",
                    predicate=lambda current: current.popup_open)
            assert _page_text(page.popup_focused_label.utf8) == label
            camera.press("ok", navigation=True, capture=False)
            camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board)
                and camera.menu().get('screen_kind') == "frames",
                f"GL {label} erase frames", seconds=15, track_frames=False)
            camera.capture()
        with _step(guide, f"BACK cancels {label} for playback"):
            camera.press("back", navigation=True, capture=False)
            camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                f"playback after canceling {label}", seconds=15, track_frames=False)


EARLY_KEY_DELAYS_MS = (0, 5, 10, 20, 40, 80, 160, 320)


def _card_photo():
    from io import BytesIO
    from PIL import Image

    data = BytesIO()
    Image.new("RGB", (160, 120), (90, 120, 150)).save(data, "JPEG")
    return data.getvalue()


def _open_playback_menu(camera):
    camera.press("menu", navigation=True, capture=False)
    return _wait_focalized_ui_page(camera, "PLAYBACK MENU", lambda current:
        _page_title(current) == "PLAYBACK MENU" and current.item_count > 1
        and camera.word("Focalized_sessionPhase") == 2)


def _close_playback_menu(camera):
    camera.press("back", navigation=True, capture=False)
    camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
        "PLAYBACK MENU closes", seconds=15, track_frames=False)


@card_files({"DCIM/100_FUJI/DSCF0001.JPG": _card_photo()})
@walkthrough("A key pressed while PLAYBACK MENU opens acts once, on the opened menu",
             role="test", feature="focalized_ui")
def playback_early_key(camera, guide):
    """MENU, then DOWN or OK a set time later, as queued contacts: the second
    press lands while the session opens over stock's playback menu."""
    from emulator.viewer.native_menu import TICKS_PER_SECOND

    with _step(guide, "Enter playback"):
        camera.tap_physical("playback_button")
        camera.wait_until(lambda: camera.render_probe()["ui_mode"] == camera.playback_ui_mode
            and camera.render_probe()["ui_idle"], "stock playback", seconds=15)
        # Stock itself ignores a MENU this soon after playback shows.
        camera.advance_ticks(TICKS_PER_SECOND * 2)
    with _step(guide, "DOWN from the first row lands on ERASE"):
        page = _open_playback_menu(camera)
        assert page.focused == 0, page.focused
        page = _press_focalized_ui(camera, "down", "DOWN to ERASE", settle=True)
        erase = page.focused
        assert _page_text(page.focused_label.utf8) == "ERASE"
        _press_focalized_ui(camera, "up", "UP to the first row", settle=True)
        _close_playback_menu(camera)

    def early(key, delay):
        camera.queue_key("menu")
        camera.wait_until(lambda: camera.word("Focalized_sessionPhase") != 0,
            "the session takes MENU", seconds=5, track_frames=False)
        if delay:
            camera.advance_ticks(delay * TICKS_PER_SECOND // 1000)
        phase = camera.word("Focalized_sessionPhase")
        camera.queue_key(key)
        camera.advance_ticks(TICKS_PER_SECOND)
        return phase, _wait_focalized_ui_page(camera, "settled PLAYBACK MENU", lambda current:
            _page_title(current) == "PLAYBACK MENU"
            and camera.word("Focalized_sessionPhase") == 2)

    results = []
    for delay in EARLY_KEY_DELAYS_MS:
        with _step(guide, f"DOWN {delay} ms after MENU lands on ERASE"):
            phase, page = early("down", delay)
            results.append(dict(key="down", delay_ms=delay, phase=phase, focused=page.focused,
                                popup=bool(page.popup_open)))
            _press_focalized_ui(camera, "up", "UP to the first row", settle=True)
            _close_playback_menu(camera)
    with _step(guide, "Leave the menu on ERASE"):
        _open_playback_menu(camera)
        _press_focalized_ui(camera, "down", "DOWN to ERASE", settle=True)
        _close_playback_menu(camera)
    for delay in EARLY_KEY_DELAYS_MS:
        with _step(guide, f"OK {delay} ms after MENU opens ERASE"):
            phase, page = early("ok", delay)
            results.append(dict(key="ok", delay_ms=delay, phase=phase, focused=page.focused,
                                popup=bool(page.popup_open)))
            if page.popup_open:
                _press_focalized_ui(camera, "back", "ERASE closes", predicate=lambda current:
                    not current.popup_open, settle=True)
            _close_playback_menu(camera)
    guide.report["playback_early_key"] = dict(erase=erase, results=results)
    assert all(any(result["key"] == key and result["phase"] == 1 for result in results)
               for key in ("down", "ok")), results
    assert all(result["focused"] == erase and result["popup"] == (result["key"] == "ok")
               for result in results), results
