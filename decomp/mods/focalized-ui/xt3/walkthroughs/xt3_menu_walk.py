"""Check the X-T3 Focalized UI menu and Q screen by their own behavior, one guide per tab.

Each tab guide drives `tools.walkthroughs.menu_crawl` over its tab with native key presses: every row is
reached, pickers open, every choice Focal lets the focus reach is applied and read back as the one the picker
holds, then the original is restored; pages open and BACK restores the parent; editors and the keyboard open
and close; toggles change and change back; a row whose OK leaves Focal hands off to a stock screen; a row
Focal shows dimmed ignores OK and an enabled row responds. Nothing is compared with the stock menu: Focal's
rows, choices, labels and order may differ from stock's. The stock menu tree of the firmware (`menu_tree` in
its registry entry) only names the tabs and marks the rows the crawl leaves alone; destructive and wireless
rows are skipped, each with the reason the crawler recorded.

A rerun can crawl only chosen rows with FUJIMOD_CRAWL_ROWS, comma-separated row paths within the tab
(`2/13,2/15/27,3/26`); `8-` is every top-level row from 8 on. The crawl descends to each chosen row and
crawls it and everything under it; every other row is skipped with 'not selected for this run'. A partial
run records a check naming its rows (`PARTIAL RUN`), so it never reads as a full-tab pass. Focal must stay healthy: no unfit label on
screen, error 0, alive. Every crawled row is one illustrated step.

The Q guide opens Q, steps every tile with the rear command dial, checks that the front dial does nothing
and that OK on a tile opens its values popup with Q still open, that BACK closes the popup and then BACK closes
Q, and that the other tiles are refreshed after a custom setting recall (C1-C7). It then
checks the rest of Focal's Q: arrows from every tile move as Focal's wrapping 4-column grid, the rear dial
walks every enumerated tile until it wraps or stops and back again, OK opens the values popup, BACK closes it and BACK or Q closes Q, with the value kept,
COLOR ignores the dial while the film is ACROS, and the custom setting refresh. Paths the harness cannot
drive stay failing checks (`Checks.unsupported`)."""
import os
import struct
import traceback

from fujimod.walkthroughs import walkthrough
from tools import firmware_registry, stock_facts
from tools.walkthroughs import menu_crawl
from tools.walkthroughs.named_checks import Checks

FIRMWARE = 'xt3-511'
STEP_HOLD_SECONDS = 0.05
QUICK_COLUMNS = 4             # xt3_quick_screen.c XT3_Q_COLUMNS
CUSTOM_SETTING_PROPERTY = 45  # xt3_quick_screen.c XT3_Q_PROPERTY_CUSTOM_SET
PAGE_QUICK_OPEN = 2           # xt3_root.c XT3_PAGE_QUICK
CLOSE_TILE = 4                # a tile the rear dial steps without recalling other settings
DIAL_LIMIT = 40               # more rear dial detents than any Q tile has choices
# Stock disables COLOR for every film from ACROS on: ACROS and its filters, MONOCHROME and its filters, SEPIA. Films are
# told by the stock effective value of the film property (764) that Q publishes as `value` after a step, never by caption
# or choice index: the FILM SIMULATION choice list is rebuilt live, so an index is only a list position.
# Choice keys of the FILM SIMULATION node in firmware/xt3/5.11/menu-tree.generated.json (I.Q. tab, from line 441).
ACROS_FILM_VALUES = frozenset({17, 19, 18, 20})        # ACROS, +Ye, +R, +G FILTER (lines 523 on)
MONOCHROME_FILM_VALUES = frozenset({8, 10, 9, 11})     # MONOCHROME, +Ye, +R, +G FILTER
SEPIA_FILM_VALUE = 5                                   # SEPIA (line 602)
MONOCHROME_FILMS = ACROS_FILM_VALUES | MONOCHROME_FILM_VALUES | {SEPIA_FILM_VALUE}
FILM_TITLE, COLOR_TITLE = 'FILM SIMULATION', 'COLOR'
MENU_STYLE_SKIP = ('MENU STYLE > X100VI reopens the menu in the X100VI look: menu.py menu_style and the '
                   'x100vi_menu guide walk it')
# Q paths of Focal that the harness cannot drive: each stays a failing check.
UNDRIVABLE = {
    'Q in movie mode': 'harness has only the record mode: no mode dial or movie control',
    'Q in playback': 'harness has no PLAY input',
    'EDIT/SAVE QUICK MENU changes the tiles': 'no check yet drives SET UP > BUTTON/DIAL SETTING > EDIT/SAVE QUICK MENU (navigation to the group works)',
    'half-press closes Q': 'harness has ADC buttons and two dials only, no shutter input',
}


def _tree():
    entry = firmware_registry.load(FIRMWARE)
    return menu_crawl.MenuTree.load(stock_facts.firmware_file(entry, 'menu-tree.generated.json'))


class GuideCrawler(menu_crawl.Crawler):
    """The crawler with one illustrated guide step per crawled row, its screenshot the row's evidence."""

    def __init__(self, camera, guide, **options):
        super().__init__(camera, guide.output / 'crawl', **options)
        self.guide, self._step_shot = guide, None

    def record(self, result, name):
        title = f'{result.tab} {"/".join(map(str, result.path)) or "tab"} {result.label}: {result.status}'
        with self.guide.step(title, result.reason, hold=STEP_HOLD_SECONDS):
            pass
        self._step_shot = self.guide.report['steps'][-1]['screenshot']
        try:
            super().record(result, name)
        finally:
            self._step_shot = None

    def shot(self, name):
        return self._step_shot or super().shot(name)

    def act(self, result, page, node, tab, label, path, i):
        # MENU STYLE > X100VI reopens the menu in the shared menu stack, which this crawl does not read.
        if result.label == 'MENU STYLE':
            result.status, result.reason = menu_crawl.SKIP, MENU_STYLE_SKIP
            return
        super().act(result, page, node, tab, label, path, i)


def _category(result):
    observed = result.detail.get('observed')
    if result.kind == 'tab':
        return 'tab shows its title and rows'
    if result.status == menu_crawl.SKIP:
        return 'skipped with a recorded reason'
    if result.detail.get('dimmed'):
        return 'rows Focal shows dimmed ignore OK'
    if observed in ('stock-screen', 'stock-action', 'closed'):
        return 'rows that leave Focal hand off to a stock screen'
    if observed == 'nothing':
        return 'enabled rows respond to OK'
    return {'picker': 'pickers open and every choice applies and is restored',
            'page': 'pages open and BACK restores the parent',
            'editor': 'editors open and close',
            'keyboard': 'the keyboard opens and closes',
            'toggle': 'toggles change and restore'}.get(observed, 'rows open and return to the page')


def _assert_report(camera, guide, report, tab):
    checks = Checks(guide)
    nodes = [menu_crawl.NodeResult(**{**node, 'path': tuple(node['path'])}) for node in report['nodes']]
    checks.check(f'{tab}: rows were crawled', len(nodes) > 1, nodes=len(nodes))
    categories = {}
    for node in nodes:
        categories.setdefault(_category(node), []).append(node)
    for name, rows in sorted(categories.items()):
        failed = [f'{"/".join(map(str, r.path))} {r.label}: {r.reason}' for r in rows if r.status == menu_crawl.FAIL]
        checks.check(f'{tab}: {name}', not failed, rows=len(rows), failed=failed)
    skipped = categories.get('skipped with a recorded reason', [])
    skips = [dict(row='/'.join(map(str, r.path)), label=r.label, reason=r.reason) for r in skipped]
    checks.check(f'{tab}: every skipped row names its reason', all(row['reason'] for row in skips), skipped=skips)
    health = camera.focal_health()
    checks.check(f'{tab}: Focal healthy at the end', health.active and not health.error
                 and not health.unfit_on_screen, health=dict(health._asdict()), deaths=report['deaths'])
    checks.check(f'{tab}: Focal never died', report['deaths'] == 0, deaths=report['deaths'])
    checks.require()


CRAWL_ROWS_ENV = 'FUJIMOD_CRAWL_ROWS'
OPEN_END = 256  # top-level index past any tab's last row; `8-` selects 8..OPEN_END


def _selected_rows():
    """The row paths named by FUJIMOD_CRAWL_ROWS, or None to crawl the whole tab."""
    text = os.environ.get(CRAWL_ROWS_ENV, '').strip()
    if not text:
        return None
    paths = []
    for item in text.split(','):
        item = item.strip()
        if item.endswith('-'):
            paths.extend((index,) for index in range(int(item[:-1]), OPEN_END))
        else:
            paths.append(tuple(int(part) for part in item.split('/')))
    return paths


def _crawl_tab(camera, guide, tab):
    rows = _selected_rows()
    crawler = GuideCrawler(camera, guide, tree=_tree(), tabs={tab}, rows=rows)
    try:
        report = crawler.crawl()
    finally:
        camera = crawler.camera
    if rows is not None:
        Checks(guide).check(f'{tab}: PARTIAL RUN, only rows {os.environ[CRAWL_ROWS_ENV]} were crawled; '
                            'not a full-tab pass', True, rows=os.environ[CRAWL_ROWS_ENV])
    _assert_report(camera, guide, report, tab)


@walkthrough('Walk the X-T3 I.Q. menu tab', role='test', feature='focalized_ui')
def i_q(camera, guide):
    _crawl_tab(camera, guide, 'I.Q.')


@walkthrough('Walk the X-T3 AF/MF menu tab', role='test', feature='focalized_ui')
def af_mf(camera, guide):
    _crawl_tab(camera, guide, 'AF/MF')


@walkthrough('Walk the X-T3 SHOOTING menu tab', role='test', feature='focalized_ui')
def shooting(camera, guide):
    _crawl_tab(camera, guide, 'SHOOTING')


@walkthrough('Walk the X-T3 FLASH menu tab', role='test', feature='focalized_ui')
def flash(camera, guide):
    _crawl_tab(camera, guide, 'FLASH')


@walkthrough('Walk the X-T3 MOVIE menu tab', role='test', feature='focalized_ui')
def movie(camera, guide):
    _crawl_tab(camera, guide, 'MOVIE')


@walkthrough('Walk the X-T3 SET UP menu tab', role='test', feature='focalized_ui')
def set_up(camera, guide):
    _crawl_tab(camera, guide, 'SET UP')


# MY MENU lists

MY_MENU_PATH = (0, 5)  # SET UP > USER SETTING > MY MENU SETTING: ADD ITEMS, RANK ITEMS, REMOVE ITEMS


def _my_menu_rows(crawler):
    """(tab index, {label: row index}) of MY MENU SETTING, located through the stock tree."""
    tree = crawler.tree
    tab = next(t['index'] for t in tree.tabs if t['tab'] == 'SET UP')
    rows = {node['label']: node['path'][-1] for node in tree.children('SET UP', MY_MENU_PATH)}
    return tab, rows


def _focus_my_menu_row(crawler, tab, row):
    """Focus a MY MENU SETTING row: from the open page directly, otherwise by opening the menu."""
    page = crawler.snap()
    if page is not None and page.tab == tab and page.depth == len(MY_MENU_PATH) and crawler.camera.page_kind() == 'rows':
        crawler.focus_row(row)
    else:
        crawler.go_to(tab, MY_MENU_PATH, row)


def _ok_on_row(crawler, tab, row):
    """OK on a MY MENU SETTING row: (whether Focal shows it dimmed, what OK did). What OK did is nothing (the
    row ignored OK), or a stock screen (or closed) that is then left."""
    camera = crawler.camera
    _focus_my_menu_row(crawler, tab, row)
    dimmed = bool(crawler.snap().focused_dimmed)
    camera.press(crawler.keys.ok, until=False, description='OK on a MY MENU SETTING row')
    if crawler.snap() is not None:
        return dimmed, 'nothing'
    camera.wait_stock_still()
    observed = crawler.stock_outcome() or 'closed'
    crawler.leave_stock_screen(tab, MY_MENU_PATH, row)
    return dimmed, observed


def _consistent(outcome):
    """A row Focal shows dimmed ignores OK; an enabled one hands off to a stock screen."""
    dimmed, observed = outcome
    return observed == ('nothing' if dimmed else 'stock-screen')


def _stock_add_one_item(crawler, tab, row):
    """ADD ITEMS is a stock screen on this build: OK on the first category, OK on its first item."""
    camera = crawler.camera
    _focus_my_menu_row(crawler, tab, row)
    camera.press(crawler.keys.ok, until=False, description='OK on ADD ITEMS')
    reached = crawler.snap() is None
    if reached:
        camera.wait_stock_still()
    reached = reached and crawler.stock_outcome() == 'stock-screen'
    trail = [camera.state()]
    if reached:
        for what in ('the first category', 'its first item'):
            camera.press(crawler.keys.ok, until=False, description=f'OK on {what} of the stock ADD ITEMS screen')
            trail.append(camera.state())
        crawler.leave_stock_screen(tab, MY_MENU_PATH, row)
    return reached, trail


def _tab_count(camera):
    """Tabs of the open Focal menu: stock lists the MY MENU tab only while it holds an item (the menu builds
    its rail from stock's tab list, xt3_menu_screen.c has_my), so the count is the empty menu's plus one."""
    state = camera.focalized_ui_menu.state(camera.board)
    if not state.tabs:
        raise AssertionError('the Focal menu is not open: the MY MENU item count cannot be read')
    return state.tabs


MY_MENU_REMOVE_ROUNDS = 8
REMOVE_POPUP_CANCEL_ROW = 0
REMOVE_POPUP_REMOVE_ROW = 1


REMOVE_LIST_UI_WORD = 0x10305  # stock's SELECT ITEM list (the physical probe's value after OK on REMOVE ITEMS)
REMOVE_LIST_UI_WORD_SEEN_BIT = 0x40000  # set on every stock list screen once an earlier stock screen ran (0x50305)


def _press_effect(camera, key, description, expect, *, visible=True):
    """Press a native key and assert the stock screen's state is as `expect` says. `visible` is whether the key
    changes the (UI word, menu flag, cursor row) state; RIGHT only opens a popup over the list and does not, so
    the press must not wait for a change."""
    before = camera.state()
    camera.press(key, until=None if visible else False, description=description)
    camera.wait_stock_still()
    after = camera.state()
    assert (after != before or not visible) and expect(after), (description, before, after)
    return after


def _stock_remove_items(crawler, tab, row, empty_tabs):
    """REMOVE ITEMS is stock's SELECT ITEM list once MY MENU has an item; OK on the list does nothing. For each
    item: RIGHT opens the popup (CANCEL focused), DOWN focuses REMOVE, OK removes the item at once and stock
    returns to MY MENU SETTING. Each press must change the screen as described. Repeat until Focal, reopened,
    shows the menu without the MY MENU tab (the item count is 0). Returns (empty, trail)."""
    camera = crawler.camera
    trail = []
    for _ in range(MY_MENU_REMOVE_ROUNDS):
        _focus_my_menu_row(crawler, tab, row)
        if _tab_count(camera) == empty_tabs:
            return True, trail
        camera.press(crawler.keys.ok, until=False, description='OK on REMOVE ITEMS')
        assert crawler.snap() is None, 'OK on REMOVE ITEMS did not hand off to a stock screen'
        camera.wait_stock_still()
        assert crawler.stock_outcome() == 'stock-screen', ('REMOVE ITEMS is not a stock screen', camera.state())
        list_state = camera.state()
        assert int(list_state['ui_word'], 16) & ~REMOVE_LIST_UI_WORD_SEEN_BIT == REMOVE_LIST_UI_WORD, ('not on the SELECT ITEM list', list_state)
        popup = _press_effect(camera, 'right', 'RIGHT opens the REMOVE popup on the item',
                              lambda s: s['cursor_row'] == REMOVE_POPUP_CANCEL_ROW, visible=False)
        focused = _press_effect(camera, 'down', 'DOWN focuses REMOVE in the popup',
                                lambda s: s['cursor_row'] == REMOVE_POPUP_REMOVE_ROW)
        removed = _press_effect(camera, crawler.keys.ok, 'OK on REMOVE removes the item',
                                lambda s: s['ui_word'] != focused['ui_word'] or s['cursor_row'] != focused['cursor_row'])
        trail.append(dict(list=list_state, popup=popup, remove=focused, removed=removed))
        crawler.leave_stock_screen(tab, MY_MENU_PATH, row)
    return _tab_count(camera) == empty_tabs, trail


@walkthrough('Walk the X-T3 MY MENU lists with an item', role='test', feature='focalized_ui')
def my_menu_lists(camera, guide):
    """RANK ITEMS and REMOVE ITEMS with MY MENU empty and with an item. While empty each row must act as
    Focal shows it: ignore OK when dimmed, hand off to a stock screen when enabled. Add one item through ADD
    ITEMS (stock's screen) and check that Focal's rail gains the MY MENU tab and that both rows hand off to a
    stock screen, then remove every item again (stock's confirm step included, until the MY MENU tab is gone)
    so the camera is back in its original state, and check RANK ITEMS acts as Focal shows it again."""
    checks = Checks(guide)
    crawler = GuideCrawler(camera, guide, tree=_tree(), tabs={'SET UP'})
    tab, rows = _my_menu_rows(crawler)
    add, rank, remove = rows['ADD ITEMS'], rows['RANK ITEMS'], rows['REMOVE ITEMS']
    crawler.open_menu()
    with guide.step('Choose SET UP > USER SETTING > MY MENU SETTING', hold=STEP_HOLD_SECONDS):
        _focus_my_menu_row(crawler, tab, add)
    _focus_my_menu_row(crawler, tab, remove)
    has_items = not crawler.snap().focused_dimmed
    empty_tabs = _tab_count(camera) - (1 if has_items else 0)
    if has_items:
        with guide.step('Remove the items already in MY MENU', hold=STEP_HOLD_SECONDS):
            cleared, trail = _stock_remove_items(crawler, tab, remove, empty_tabs)
        checks.check('MY MENU: setup removed every leftover item (the MY MENU tab is gone)', cleared,
                     tabs_when_empty=empty_tabs, trail=trail)
        assert cleared, ('MY MENU could not be emptied before the walk', empty_tabs)
    dimmed_when_empty = {}
    for name, row in (('RANK ITEMS', rank), ('REMOVE ITEMS', remove)):
        _focus_my_menu_row(crawler, tab, row)
        dimmed_when_empty[name] = bool(crawler.snap().focused_dimmed)
    checks.check('MY MENU: the walk starts empty: no MY MENU tab, RANK ITEMS and REMOVE ITEMS dimmed',
                 _tab_count(camera) == empty_tabs and all(dimmed_when_empty.values()),
                 tabs=_tab_count(camera), tabs_when_empty=empty_tabs, dimmed=dimmed_when_empty)
    empty = {name: _ok_on_row(crawler, tab, row) for name, row in (('RANK ITEMS', rank), ('REMOVE ITEMS', remove))}
    checks.check('MY MENU: with no items RANK ITEMS and REMOVE ITEMS ignore OK when dimmed, else hand off to a '
                 'stock screen', all(map(_consistent, empty.values())),
                 outcomes={name: dict(dimmed=d, observed=o) for name, (d, o) in empty.items()})
    added = False
    try:
        with guide.step('Choose ADD ITEMS and add one item', hold=STEP_HOLD_SECONDS):
            added, trail = _stock_add_one_item(crawler, tab, add)
        tabs = _tab_count(camera) if added else None
        checks.check('MY MENU: ADD ITEMS hands off to a stock screen and the added item brings the MY MENU tab',
                     added and tabs == empty_tabs + 1, tabs=tabs, tabs_when_empty=empty_tabs, trail=trail)
        for name, row in (('RANK ITEMS', rank), ('REMOVE ITEMS', remove)):
            with guide.step(f'Choose {name}', hold=STEP_HOLD_SECONDS):
                dimmed, observed = _ok_on_row(crawler, tab, row)
            checks.check(f'MY MENU: with an item {name} is enabled and OK hands off to a stock screen',
                         not dimmed and observed == 'stock-screen', dimmed=dimmed, observed=observed)
    finally:
        if added:
            with guide.step('Choose REMOVE ITEMS and remove the item again', hold=STEP_HOLD_SECONDS):
                removed, trail = _stock_remove_items(crawler, tab, remove, empty_tabs)
            restored = _ok_on_row(crawler, tab, rank) if removed else None
            checks.check('MY MENU: every item was removed (the MY MENU tab is gone) and RANK ITEMS acts as Focal '
                         'shows it', removed and _consistent(restored), removed=removed,
                         rank=restored and dict(dimmed=restored[0], observed=restored[1]),
                         tabs_when_empty=empty_tabs, trail=trail)
    health = crawler.camera.focal_health()
    checks.check('MY MENU: Focal healthy at the end', health.active and not health.error
                 and not health.unfit_on_screen, health=dict(health._asdict()))
    checks.require()


# Q

def _quick_open(camera):
    return camera.focalized_ui_menu.state(camera.board).open_page == PAGE_QUICK_OPEN


def _values_open(camera):
    """Whether a tile's values popup is up (Focalized_Xt3QuickAssignState `open` with `values`, xt3_look.h)."""
    state = struct.unpack('<7I', camera.read(camera.mod_address('Focalized_xt3QuickAssignState'), 28))
    return bool(state[0] and state[6])


def _quick_values(camera):
    state = camera.quick_state()
    return [bytes(state.values[i]).split(b'\0')[0].decode() for i in range(len(state.values))]


def _quick_titles(camera):
    state = camera.quick_state()
    return [bytes(state.titles[i]).split(b'\0')[0].decode() for i in range(len(state.titles))]


def _move_to(camera, slot):
    """Focus a Q tile with the D-pad: right steps within the row, down within the column (both wrap)."""
    for key, axis in (('right', lambda f: f % QUICK_COLUMNS), ('down', lambda f: f // QUICK_COLUMNS)):
        while axis(camera.quick_state().focus) != axis(slot):
            focus = camera.quick_state().focus
            camera.press(key, until=lambda f=focus: camera.quick_state().focus != f,
                         description=f'Q focus toward tile {slot}')


def _step(guide, camera, title, text=''):
    del camera
    return guide.step(title, text, hold=STEP_HOLD_SECONDS)


# The rest of Focal's Q

def _key(camera, slot):
    """The focused tile's identity: its label and its choice index (some tiles show only an icon)."""
    state = camera.quick_state()
    return _quick_values(camera)[slot], state.current


def _open_q(camera):
    if not _quick_open(camera):
        camera.press('quick', until=lambda: _quick_open(camera), description='Q to open')


def _close_q(camera, key):
    camera.press(key, until=lambda: not _quick_open(camera), description=f'{key} to close Q')


def _require_q_idle(camera, where):
    """Q is open with no values popup up, so the next dial turn steps the focused tile."""
    open_, popup = _quick_open(camera), _values_open(camera)
    if not open_ or popup:
        raise AssertionError(f'Q is not idle {where}: q_open={open_} values_popup={popup} '
                             f'focus={camera.quick_state().focus}')


def _popup_round_trip(camera, checks, label):
    """OK opens the focused tile's values popup with Q open; BACK closes the popup and leaves Q open."""
    camera.press('menu_ok', until=lambda: _values_open(camera), description='OK to open the values popup')
    checks.check(f'Q: {label}: OK opens the values popup and Q stays open', _values_open(camera) and _quick_open(camera))
    camera.press('back', until=lambda: not _values_open(camera), description='BACK to close the values popup')
    checks.check(f'Q: {label}: BACK closes the values popup and Q stays open',
                 not _values_open(camera) and _quick_open(camera))


def _focus(camera, slot):
    _move_to(camera, slot)
    return camera.quick_state().focus == slot


FOCUS_MODE_CONTROL = 'focus_mode_selector'
MANUAL_FOCUS_POSITION = 'M'


def _require_autofocus_lever(camera):
    """Stock greys out AF MODE while the focus mode lever is on M, so the AF MODE tile cannot step there."""
    position = camera.control_position(FOCUS_MODE_CONTROL)
    if position == MANUAL_FOCUS_POSITION:
        raise AssertionError('set the focus mode lever to S or C: AF MODE cannot change in MF '
                             f'({FOCUS_MODE_CONTROL}={position})')
    return position


def _timeout_context(camera, label, error):
    """A TimeoutError that names the tile and what Focal's quick step reports, so a stuck apply is diagnosable."""
    state = camera.quick_state()
    film_tile = _slot_titled(camera, FILM_TITLE)
    film = _quick_values(camera)[film_tile] if film_tile is not None else None
    return TimeoutError(f'{error}: {label}: film={film!r} '
                        f'apply_refused={state.apply_refused} apply_count={state.apply_count} '
                        f'property={state.property} focus_mode={camera.control_position(FOCUS_MODE_CONTROL)}')


def _rear(camera, steps):
    """One rear dial detent; whether Focal applied a choice (False at a stop or a refused setting)."""
    count = camera.quick_state().apply_count
    try:
        camera.turn_dial('rear_command_dial', steps, until=lambda: camera.quick_state().apply_count != count,
                         description='the rear dial to apply')
    except TimeoutError:
        pass
    return camera.quick_state().apply_count != count


def _slot_titled(camera, title):
    titles = _quick_titles(camera)
    return titles.index(title) if title in titles else None


def _grid_move(slot, key, tiles):
    """Where Focal's Q moves focus (xt3_quick_screen.c): left and right step through the row, up and down
    through the column, both wrapping."""
    if key in ('left', 'right'):
        column = (slot % QUICK_COLUMNS + (1 if key == 'right' else -1)) % QUICK_COLUMNS
        return slot - slot % QUICK_COLUMNS + column
    return (slot + (QUICK_COLUMNS if key == 'down' else -QUICK_COLUMNS)) % tiles


def _arrow_checks(camera, checks):
    titles = _quick_titles(camera)
    tiles = camera.quick_state().tiles
    bad = []
    for slot in range(len(titles)):
        for key in ('left', 'right', 'up', 'down'):
            if not _focus(camera, slot):
                bad.append(f'{slot}:{key}: could not focus tile {slot}')
                continue
            expected = _grid_move(slot, key, tiles)
            print(f'ARROW {slot} {key}', flush=True)
            try:
                camera.press(key, until=lambda s=slot: camera.quick_state().focus != s,
                             description=f'Q focus to leave tile {slot} on {key}')
            except TimeoutError:
                pass                    # focus stayed; the comparison below reports it
            got = camera.quick_state().focus
            if got != expected or not _quick_open(camera):
                bad.append(f'{slot}:{key}: focus {got} (grid {expected}), open {_quick_open(camera)}')
    checks.check('Q: arrows from every tile move through the wrapping 4-column grid and Q stays open',
                 not bad, moves=len(titles) * 4, wrong=bad)


def _dial_walk(camera, slot, steps):
    """Rear dial detents in one direction until the tile is back at its start (wrap) or a detent applies
    nothing (stop). Returns (keys after each applied detent, 'wrap', 'stop' or None, Q stayed open)."""
    start, keys, open_always = _key(camera, slot), [], True
    for _ in range(DIAL_LIMIT):
        applied = _rear(camera, steps)
        open_always &= _quick_open(camera)
        if not applied:
            return keys, 'stop', open_always
        keys.append(_key(camera, slot))
        if keys[-1] == start:
            return keys, 'wrap', open_always
    return keys, None, open_always


def _sweep_problems(start, plus, plus_end, minus, minus_end, open_always):
    problems = [] if open_always else ['Q closed during a rear dial turn']
    walk = [start] + plus
    if plus_end is None:
        problems.append(f'{DIAL_LIMIT} detents neither wrapped to the start nor stopped')
        return problems
    if len(set(walk + minus)) < 2:
        problems.append('the rear dial never changed the tile')
    if plus_end == 'wrap':
        distinct = walk[:-1]
        if len(set(distinct)) != len(distinct):
            problems.append(f'a value repeated before the dial wrapped: {distinct}')
        if minus_end != 'wrap' or minus != walk[::-1][1:]:
            problems.append(f'minus detents did not retrace the plus walk: {minus}')
    else:
        # Stopped at one end: minus retraces the plus walk to the start, then goes on to the other end.
        back = walk[::-1][1:]
        if minus_end != 'stop' or minus[:len(back)] != back:
            problems.append(f'minus detents did not retrace the plus walk before stopping: {minus}')
    return problems


def _restore(camera, slot, start):
    for steps in (1, -1):
        for _ in range(DIAL_LIMIT):
            if _key(camera, slot) == start:
                return True
            if not _rear(camera, steps):
                break
    return _key(camera, slot) == start


def _rear_dial_checks(camera, checks):
    titles = _quick_titles(camera)
    mask = camera.quick_state().enumerated_mask
    for slot in range(len(titles)):
        if not titles[slot] or not mask >> slot & 1:
            continue
        name = f'Q: rear dial walks {titles[slot]} until it wraps or stops, and back'
        try:
            if not _focus(camera, slot):
                checks.check(name, False, slot=slot, reason='tile could not be focused')
                continue
            start = _key(camera, slot)
            plus, plus_end, open_plus = _dial_walk(camera, slot, 1)
            minus, minus_end, open_minus = _dial_walk(camera, slot, -1)
            problems = _sweep_problems(start, plus, plus_end, minus, minus_end, open_plus and open_minus)
            checks.deferred = True      # the screenshot waits until the tile is restored
            checks.check(name, not problems, slot=slot, start=start, plus=plus, plus_end=plus_end,
                         minus=minus, minus_end=minus_end, problems=problems)
            checks.deferred = False
            checks.check(f'Q: {titles[slot]} restored after the sweep', _restore(camera, slot, start),
                         original=start, now=_key(camera, slot))
            if problems:
                checks.shoot(name)
        except Exception as error:
            checks.deferred = False
            checks.check(name, False, slot=slot, error=f'{type(error).__name__}: {error}')


def _front_dial_checks(camera, checks):
    titles = _quick_titles(camera)
    bad = []
    for slot in range(len(titles)):
        if not titles[slot]:
            continue
        _focus(camera, slot)
        before = (camera.quick_state().focus, _quick_values(camera), camera.quick_state().apply_count)
        for steps in (1, -1):
            camera.turn_dial('front_command_dial', steps, description='the front dial')
        after = (camera.quick_state().focus, _quick_values(camera), camera.quick_state().apply_count)
        if after != before or not _quick_open(camera):
            bad.append(f'{slot} {titles[slot]}: {before[:1]}->{after[:1]} open {_quick_open(camera)}')
    checks.check('Q: front dial does nothing on every tile and Q stays open', not bad, wrong=bad)


def _close_key_checks(camera, checks, guide):
    slot = CLOSE_TILE
    title = _quick_titles(camera)[slot]
    for key in ('back', 'quick'):
        _open_q(camera)
        _focus(camera, slot)
        original = _quick_values(camera)[slot]
        applied = _rear(camera, 1)
        changed = _quick_values(camera)[slot]
        _popup_round_trip(camera, checks, f'before {key}')
        _close_q(camera, key)
        closed = not _quick_open(camera)
        _open_q(camera)
        kept = _quick_values(camera)[slot]
        checks.check(f'Q: {key} closes Q and the dial-changed {title} persists',
                     applied and closed and kept == changed != original, key=key, original=original,
                     changed=changed, after_reopen=kept, closed=closed)
        _focus(camera, slot)
        _rear(camera, -1)
        with guide.step(f'{key} closed Q and kept the value', hold=STEP_HOLD_SECONDS):
            pass
    checks.check('Q: the tile was restored after the close keys',
                 _quick_values(camera)[slot] != '' and _quick_open(camera))


def _dimmed_checks(camera, checks):
    """COLOR does not apply to a monochrome film: with ACROS chosen the rear dial must leave it unchanged."""
    film_tile, color_tile = _slot_titled(camera, FILM_TITLE), _slot_titled(camera, COLOR_TITLE)
    if film_tile is None or color_tile is None:
        checks.check('Q: FILM SIMULATION and COLOR tiles are listed', False, titles=_quick_titles(camera))
        return
    _focus(camera, film_tile)
    original = _film_value(camera)
    reached = original in ACROS_FILM_VALUES
    for _ in range(DIAL_LIMIT):
        if reached or not _rear(camera, 1):
            break
        reached = camera.quick_state().value in ACROS_FILM_VALUES
    checks.check('Q: the film can be set to ACROS', reached, film=_quick_values(camera)[film_tile],
                 effective=camera.quick_state().value)
    focusable = _focus(camera, color_tile)
    before = (_quick_values(camera)[color_tile], camera.quick_state().current, camera.quick_state().apply_count)
    _rear(camera, 1)
    _rear(camera, -1)
    after = (_quick_values(camera)[color_tile], camera.quick_state().current, camera.quick_state().apply_count)
    checks.check('Q: with ACROS COLOR is focusable and the rear dial leaves it unchanged',
                 reached and focusable and after[:2] == before[:2] and _quick_open(camera),
                 focused=focusable, before=before, after=after)
    _focus(camera, film_tile)
    restored, now = _restore_film(camera, original)
    checks.check('Q: the film was restored after the dimmed check', restored, original_effective=original,
                 final_effective=now)


def _custom_slot_checks(camera, checks):
    titles = _quick_titles(camera)
    tile = next((slot for slot in range(len(titles)) if titles[slot] and _focus(camera, slot)
                 and camera.quick_state().property == CUSTOM_SETTING_PROPERTY), None)
    if tile is None:
        # The property is published once a tile is changed: step each tile once to find the custom one.
        for slot in range(len(titles)):
            if titles[slot] and _focus(camera, slot) and _rear(camera, 1):
                found = camera.quick_state().property == CUSTOM_SETTING_PROPERTY
                _rear(camera, -1)
                if found:
                    tile = slot
                    break
    if tile is None:
        checks.check('Q: a custom setting tile is listed', False, titles=titles)
        return
    _focus(camera, tile)
    original = _key(camera, tile)
    others_changed, closed_early = False, False
    previous = _quick_values(camera)
    for _ in range(DIAL_LIMIT):
        if not _rear(camera, 1):
            break
        closed_early |= not _quick_open(camera)
        now = _quick_values(camera)
        others_changed |= any(a != b for i, (a, b) in enumerate(zip(previous, now)) if i != tile)
        previous = now
        if _key(camera, tile) == original:
            break
    checks.check('Q: the other tiles update while Q stays open after a custom setting change',
                 others_changed and not closed_early, others_changed=others_changed, closed_early=closed_early)
    _focus(camera, tile)
    _rear(camera, 1)
    shown = _quick_values(camera)
    _close_q(camera, 'back')
    _open_q(camera)
    checks.check('Q: values shown with Q open equal the values read when Q reopens', _quick_values(camera) == shown,
                 shown=shown, reread=_quick_values(camera))
    _focus(camera, tile)
    checks.check('Q: the custom setting was restored', _restore(camera, tile, original),
                 original=original, now=_key(camera, tile))


def _undrivable_checks(checks):
    for path, why in UNDRIVABLE.items():
        checks.unsupported(f'Q: {path}', f'not drivable by the harness: {why}')


class ShotChecks(Checks):
    """Checks that also save a screenshot of Q when one fails while Q is on screen."""

    def __init__(self, guide, camera):
        super().__init__(guide)
        self.camera, self.deferred = camera, False

    def check(self, name, passed, **evidence):
        result = super().check(name, passed, **evidence)
        if not result and not self.deferred:
            self.shoot(name, evidence)
        return result

    def shoot(self, name, evidence=None):
        if 'unsupported' not in (evidence or {}) and _quick_open(self.camera):
            with self.guide.step(f'FAILED {name}', '', hold=STEP_HOLD_SECONDS):
                pass


def _stage(checks, name, run, *args):
    """Run one stage; an emulator or harness error fails a check that names it instead of ending the guide."""
    try:
        run(*args)
    except Exception as error:
        checks.check(f'Q: {name} ran to completion', False, error=f'{type(error).__name__}: {error}',
                     trace=traceback.format_exc()[-1500:])
        return False
    return True


def _focal_q_checks(camera, guide):
    checks = ShotChecks(guide, camera)
    _open_q(camera)
    for name, run, args in (('arrow navigation', _arrow_checks, (camera, checks)),
                            ('rear dial sweep', _rear_dial_checks, (camera, checks)),
                            ('front dial', _front_dial_checks, (camera, checks)),
                            ('OK, BACK and Q closing', _close_key_checks, (camera, checks, guide)),
                            ('COLOR with ACROS', _dimmed_checks, (camera, checks)),
                            ('custom setting refresh', _custom_slot_checks, (camera, checks))):
        if not _stage(checks, name, run, *args):
            break
    with _step(guide, camera, 'Q checked'):
        pass
    _undrivable_checks(checks)


def _film_value(camera):
    """The focused film tile's stock effective value. Q publishes it only after a step, so step one detent and back."""
    for steps in (1, -1):
        if _rear(camera, steps):
            _rear(camera, -steps)
            return camera.quick_state().value
    return None


def _off_monochrome(camera):
    """Step the rear dial back, the way that reaches ETERNA soonest, until the film is a color film."""
    value = _film_value(camera)
    for _ in range(DIAL_LIMIT):
        if value not in MONOCHROME_FILMS:
            return True
        if not _rear(camera, -1):
            break
        value = camera.quick_state().value
    return value not in MONOCHROME_FILMS


def _restore_film(camera, original):
    """Step the rear dial until the film's effective value is the original one; its value afterwards."""
    now = _film_value(camera)
    for steps in (1, -1):
        for _ in range(DIAL_LIMIT):
            if now == original:
                return True, now
            if not _rear(camera, steps):
                break
            now = camera.quick_state().value
    return now == original, now


def _step_tiles(camera, guide, checks, titles, mask, before=None):
    """Step every listed tile with the rear dial and assert it changes and restores."""
    changed, fixed, recalled = [], [], None
    for slot in range(len(titles)):
        if not titles[slot]:
            continue
        if before is not None:
            before(slot)
        _move_to(camera, slot)
        _require_q_idle(camera, f'before the rear dial steps {titles[slot]}')
        enumerated = bool(mask >> slot & 1)
        value = _quick_values(camera)[slot]
        index = camera.quick_state().current
        count = camera.quick_state().apply_count
        try:
            camera.turn_dial('rear_command_dial', 1,
                             until=(lambda c=count: camera.quick_state().apply_count != c) if enumerated else None,
                             description=f'the rear dial to step {titles[slot]}')
        except TimeoutError as error:
            raise _timeout_context(camera, titles[slot], error) from error
        state = camera.quick_state()
        stepped = _quick_values(camera)[slot]
        moved = state.current
        row = dict(slot=slot, title=titles[slot], before=value, after=stepped, choice_before=index,
                   choice_after=moved, property=state.property,
                   applied=state.apply_count - count, refused=state.apply_refused, effective=state.value,
                   q_open=_quick_open(camera))
        if enumerated:
            # A recall rewrites the shooting settings, and what the recalled setting holds can make stock leave Q;
            # whether Q stays open is graded by the custom setting refresh check, not by this step.
            recall = state.property == CUSTOM_SETTING_PROPERTY
            checks.check(f'Q: rear dial changes {titles[slot]}',
                         (stepped != value or moved != index) and (recall or _quick_open(camera)), **row)
            if state.property == CUSTOM_SETTING_PROPERTY:
                recalled = row
                after_values = _quick_values(camera)
                if _quick_open(camera):
                    camera.press('back', until=lambda: not _quick_open(camera), description='Q to close')
                camera.press('quick', until=lambda: _quick_open(camera), description='Q to reopen')
                reread = _quick_values(camera)
                checks.check(f'Q: other tiles are refreshed after a {titles[slot]} change',
                             reread == after_values, shown=after_values, reread=reread)
                _move_to(camera, slot)
                _require_q_idle(camera, f'after Q reopened on {titles[slot]}')
            with _step(guide, camera, f'{titles[slot]}: {value} to {stepped}'):
                pass
            # Reopening Q resets its apply count and rereads every tile, so wait for the apply, not for a changed tile.
            back_count = camera.quick_state().apply_count
            if state.property == CUSTOM_SETTING_PROPERTY:
                # Stock's Q open holds BASE while the recalled setting stays applied. Step the way the first
                # detent went (+1 gave BASE to the recalled setting) and back, so no other custom setting is recalled.
                reopened = camera.quick_state().current
                checks.check(f'Q: reopened {titles[slot]} holds BASE', reopened == index, **row, reopened=reopened)
                try:
                    camera.turn_dial('rear_command_dial', 1,
                                     until=lambda: camera.quick_state().apply_count != back_count,
                                     description='the rear dial to the recalled setting')
                except TimeoutError as error:
                    raise _timeout_context(camera, titles[slot], error) from error
                recalled_again = camera.quick_state().current
                checks.check(f'Q: rear dial recalls the same setting again on {titles[slot]}', recalled_again == moved,
                             **row, recalled=recalled_again)
                back_count = camera.quick_state().apply_count
                camera.turn_dial('rear_command_dial', -1,
                                 until=lambda: camera.quick_state().apply_count != back_count,
                                 description='the rear dial back to BASE')
            else:
                camera.turn_dial('rear_command_dial', -1,
                                 until=lambda: camera.quick_state().apply_count != back_count,
                                 description='the rear dial back')
            restored = (_quick_values(camera)[slot], camera.quick_state().current)
            checks.check(f'Q: rear dial restores {titles[slot]}', restored == (value, index), **row,
                         restored=restored)
            _require_q_idle(camera, f'after the rear dial restored {titles[slot]}')
            changed.append(slot)
        else:
            checks.check(f'Q: {titles[slot]} (not enumerated) ignores the rear dial',
                         stepped == value and moved == index, **row)
            fixed.append(dict(slot=slot, title=titles[slot], reason='tile has no enumerated choices'))
    return changed, fixed, recalled


@walkthrough('Walk the X-T3 Q menu', role='test', feature='focalized_ui')
def q_menu(camera, guide):
    checks = Checks(guide)
    camera.press('quick', until=lambda: _quick_open(camera),
                 description='Q to open')
    state = camera.quick_state()
    tiles, mask = state.tiles, state.enumerated_mask
    with _step(guide, camera, 'Q opened'):
        pass
    checks.check('Q: tiles are listed', tiles > 0, tiles=tiles, enumerated_mask=mask)
    titles = _quick_titles(camera)
    _require_autofocus_lever(camera)
    film_tile = _slot_titled(camera, FILM_TITLE)
    color_tile = _slot_titled(camera, COLOR_TITLE)
    film_start = None
    if film_tile is not None:
        _move_to(camera, film_tile)
        film_start = _film_value(camera)
        checks.check('Q: the film simulation value was read before the tile steps', film_start is not None,
                     original_effective=film_start)

    def color_film_before_color(slot):
        # Stock disables COLOR under a monochrome film, and the SELECT recall rewrites the film, so the film
        # is made a color film right before the COLOR tile, after any recall and its restore.
        if film_tile is None or slot != color_tile:
            return
        _move_to(camera, film_tile)
        colored = _off_monochrome(camera)
        checks.check('Q: the film was moved off a monochrome film for the COLOR step', colored,
                     original_effective=film_start, film=_quick_values(camera)[film_tile],
                     effective=camera.quick_state().value)

    try:
        changed, fixed, recalled = _step_tiles(camera, guide, checks, titles, mask, color_film_before_color)
    finally:
        if film_start is not None and _quick_open(camera):
            _move_to(camera, film_tile)
            restored, now = _restore_film(camera, film_start)
            checks.check('Q: the film was restored after the tile steps', restored,
                         original_effective=film_start, final_effective=now)
    checks.check('Q: every listed tile was stepped or named as not enumerated',
                 len(changed) + len(fixed) == len([t for t in titles if t]), stepped=changed, fixed=fixed)
    checks.check('Q: a custom setting tile exists to check refresh', recalled is not None)
    # The front dial does nothing.
    _move_to(camera, 0)
    snapshot = (camera.quick_state().focus, _quick_values(camera), camera.quick_state().apply_count)
    for steps in (1, -1):
        camera.turn_dial('front_command_dial', steps, description='the front dial')
    after = (camera.quick_state().focus, _quick_values(camera), camera.quick_state().apply_count)
    checks.check('Q: front dial does nothing and Q stays open', after == snapshot and _quick_open(camera),
                 before=snapshot, after=after)
    with _step(guide, camera, 'Front dial turned, Q still open'):
        pass
    _popup_round_trip(camera, checks, 'front dial')
    with _step(guide, camera, 'OK opened the values popup, BACK closed it'):
        pass
    camera.press('back', until=lambda: not _quick_open(camera), description='BACK to close Q')
    checks.check('Q: BACK closes Q', not _quick_open(camera))
    with _step(guide, camera, 'BACK closed Q'):
        pass
    _focal_q_checks(camera, guide)
    checks.require()
