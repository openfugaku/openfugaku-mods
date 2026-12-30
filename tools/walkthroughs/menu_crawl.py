"""A body-agnostic deep crawler for a Focalized UI menu, driven by native key presses.

The camera exposes (see `CrawlCamera`): `published_snapshot()` (an AppSnapshot with Focal's `focused_dimmed`
flag, or None while the page is closed), `page_kind()` ('rows', 'picker', 'editor', 'keyboard' or
'quick'), `focal_health()`, `press(key, until=..., description=...)` and `capture()` (a frame with
`save(path)`). Nothing about tab counts, headings or pixel sizes is typed here: tab and row counts come from
the snapshot. The crawl checks Focal's own behavior, never what the stock menu shows: the optional menu tree
(`MenuTree`) only names the tabs and says which rows the crawl leaves alone (rows that run a stock command,
rows with no row of their own, destructive rows).

Per tab the crawl is depth first. Rows are walked with DOWN until focus wraps. A row Focal shows dimmed must
ignore OK. On any other row the crawler acts on what OK does: a picker is opened, its choices walked with DOWN
until focus wraps, every reachable choice applied and read back as the one the picker holds, then the
original restored (a choice that opens a page instead is entered and left with BACK); a page is entered,
crawled and left with BACK, which must restore tab, depth, focus and count; an editor or the keyboard is
opened and left; a toggle changes in place and is changed back; a row whose OK leaves Focal must hand off to
a stock screen, which is then left. An enabled row that does nothing on OK fails. After every press the
health counters are checked: Focal active, no error, no unfit label in the latest layout
(`Focal_unfitLabelsLastBuild`; the cumulative `FM_FocalRenderer_unfitLabels` adds every frame's count, so a single label
held for many frames inflates it) and the blank layer overflow count not above the highest value seen so far
(it accumulates, so a node that raises it fails once, not for every later node). A Focal death is recorded,
the camera is rebooted through `reboot`, and the crawl resumes at the next row."""
from tools.walkthroughs.card_json import card_json
import json
import re
import time
from dataclasses import asdict, dataclass, field
from pathlib import Path
from typing import NamedTuple, Optional, Protocol

PASS, FAIL, SKIP = 'PASS', 'FAIL', 'SKIP'

# Rows that run a stock action or change the camera beyond a menu setting.
DESTRUCTIVE = re.compile(
    r'FORMAT|RESET|SAVE(?! DATA)|FIRMWARE|SHUT ?DOWN|POWER OFF|DELETE|ERASE|INITIALIZE|UPDATE|SENSOR CLEAN', re.I)
# Rows whose toggle drops the USB session the crawler drives the camera through.
USB_SESSION = re.compile(r'USB DEBUGGING', re.I)
# Rows (or any ancestor row) whose OK writes internal flash or installs or removes boot code: BOOT SETUP
# (boot-setup, sd-autostart on the xpp bodies), BOOT RECOVERY and RESTORE STOCK BOOT (sd-autostart). Its
# MANUAL and AUTOMATIC choices are covered by the parent. BACK UP rows only read internal storage.
INTERNAL_WRITE = re.compile(r'BOOT SETUP|BOOT RECOVERY|RESTORE STOCK BOOT', re.I)
# Tree kinds whose OK runs a stock command or has no row of its own: not exercised.
SKIPPED_KINDS = {'leaf-action': 'runs a stock command', 'property-only': 'no row of its own to open'}
# What OK did to the menu, beyond what opened: closed = Focal's page vanished and the camera is back in REC;
# stock-screen = the page vanished and the UI mode or menu flag shows a stock screen; stock-action = the
# hand-off ran a stock action and ended in REC; nothing = no change; refused = a dimmed row ignored OK.


class Health(NamedTuple):
    active: bool
    error: int
    unfit_on_screen: int
    blank_layer_overflows: int


class Keys(NamedTuple):
    ok: str = 'menu_ok'
    back: str = 'back'
    up: str = 'up'
    down: str = 'down'
    rail_in: str = 'left'
    rail_out: str = 'right'
    tab_dial: Optional[str] = 'front_command_dial'


class CrawlCamera(Protocol):
    def published_snapshot(self): ...
    def page_kind(self) -> str: ...
    def focal_health(self) -> Health: ...
    def press(self, key, until=None, *, description=None): ...
    # Optional: def disabled_choices(self) -> set[int] | None, the open picker's choices the reader shows
    # as disabled (None or absent: the reader cannot tell).
    def capture(self): ...


class Died(Exception):
    """Focal stopped or reported an error, or its page closed."""


class UsbRequestTimeout(TimeoutError):
    """The camera did not answer a USB request."""


def unanswered_request(error):
    """True for a USB request the camera never answered: the camera is gone, unlike a wait-for-effect timeout
    (a press whose effect never showed)."""
    return isinstance(error, UsbRequestTimeout)


class CameraLost(Exception):
    """The camera stopped answering USB requests. Not a Died: a reboot cannot be asked of a camera that is
    gone, so the crawl ends here."""


class CheckFailed(AssertionError):
    pass


# A stock icon label is `#icon:0xff00091f`; Focal draws the same icon as the private-use glyph U+10E91F: the
# resource id's low 16 bits offset into the plane 16 block that starts at U+10E000 (seen on F-Log/HLG RECORDING).
ICON_LABEL = re.compile(r'#icon:0x[0-9a-f]{4}([0-9a-f]{4})', re.I)
ICON_GLYPH_BASE = 0x10E000


def icon_glyphs(text):
    return ICON_LABEL.sub(lambda m: chr(ICON_GLYPH_BASE + int(m.group(1), 16)), text or '')


def norm(text):
    text = icon_glyphs(text)
    return re.sub(r'\s+', ' ', re.sub(r'[-]', '', text or '')).strip().upper()


def text_of(value):
    return bytes(value.utf8).split(b'\0')[0].decode('utf-8', 'replace')


class HealthBaseline:
    """Unfit labels fail while the latest layout has any; blank layer overflows fail when they rise."""

    def __init__(self, health):
        self.overflows = health.blank_layer_overflows
        self.start = (0, self.overflows)

    def problems(self, health):
        found = []
        if not health.active or health.error:
            found.append(f'Focal inactive or in error: active={int(health.active)} error={health.error}')
        if health.unfit_on_screen:
            found.append(f'{health.unfit_on_screen} unfit labels on the current screen')
        if health.blank_layer_overflows > self.overflows:
            found.append(f'blank layer overflows rose {self.overflows} -> {health.blank_layer_overflows}')
            self.overflows = health.blank_layer_overflows
        return found


def parent_drift(before, after, *, fields=('tab', 'depth', 'focus', 'item_count')):
    """The fields a BACK must restore that differ: {field: (before, after)}."""
    return {name: (getattr(before, name), getattr(after, name)) for name in fields
            if getattr(before, name) != getattr(after, name)}


class MenuTree:
    """The stock menu tree (a generated JSON): nodes by (tab label, row index path). The crawl reads it for
    tab names and to classify rows it leaves alone, never as the expected menu."""

    def __init__(self, document):
        self.tabs = [t for t in document['tabs'] if t.get('index') is not None and t['index'] < 90]
        self.nodes = {(n['tab'], tuple(n['path'])): n for n in document['nodes']}
        self._children = {}
        for (tab, path), node in self.nodes.items():
            self._children.setdefault((tab, path[:-1]), []).append(node)

    @classmethod
    def load(cls, path):
        return cls(card_json(Path(path).read_text()))

    def tab(self, index):
        return next((t for t in self.tabs if t['index'] == index), None)

    def node(self, tab, path):
        return self.nodes.get((tab, tuple(path)))

    def children(self, tab, path):
        return list(self._children.get((tab, tuple(path)), ()))

    def match(self, tab, parent, label, index, used):
        """The stock child of `parent` that a Focal row labeled `label` runs: same normalized label, the first
        one not taken yet (a repeated label such as AF-C's 1 to 6 goes in order), else the one at `index`.
        None for a row stock lacks (a mod row)."""
        wanted = norm(label)
        found = [n for n in self.children(tab, parent) if wanted and norm(n.get('label')) == wanted]
        free = [n for n in found if tuple(n['path']) not in used]
        pool = free or found
        if not pool:
            return None
        return next((n for n in pool if n['path'][-1] == index), pool[0])


@dataclass
class NodeResult:
    tab: str
    path: tuple
    label: str
    kind: str
    status: str
    reason: str = ''
    screenshot: Optional[str] = None
    seconds: float = 0.0
    detail: dict = field(default_factory=dict)


class Crawler:
    def __init__(self, camera, output, *, tree=None, keys=Keys(), reboot=None, tabs=None, rows=None,
                 max_depth=8, max_deaths=6, log=print, recheck_quiet=250_000_000):
        self.camera, self.output, self.tree, self.keys = camera, Path(output), tree, keys
        self.reboot, self.log, self.max_depth, self.max_deaths = reboot, log, max_depth, max_deaths
        self.tab_filter = tabs
        # rows: row paths (tuples of row indexes within a tab) to crawl, or None for every row
        self.row_paths = None if rows is None else [tuple(path) for path in rows]
        self.recheck_quiet = recheck_quiet
        self.results = []
        self.pending = []
        self._seen = set()
        self._stock = {}  # (tab, Focal row path) -> the stock tree path of the row matched there
        self._used = {}   # (tab, Focal page path) -> stock row paths already matched on that page
        self._shots = 0
        self.health = None
        self.deaths = 0
        self.row = None  # (tab label, path, label) of the row being visited
        state = getattr(camera, 'stock_state', None)
        self.rec_state = state() if state is not None and camera.published_snapshot() is None else None
        self.output.mkdir(parents=True, exist_ok=True)
        self._journal = (self.output / 'nodes.jsonl').open('a')

    # Observation and input

    def snap(self):
        return self.camera.published_snapshot()

    def _check_health(self, description='', closing_ok=False):
        """`closing_ok`: Focal's page may have closed on purpose (an OK hands the row to stock): inactive with
        no error is then not a death, and the caller classifies the closed page."""
        health = self.camera.focal_health()
        if closing_ok and not health.active and not health.error:
            return
        held = f'{health.unfit_on_screen} unfit labels on the current screen' in self._seen
        if health.unfit_on_screen and not held and hasattr(self.camera, 'settle'):
            # A layout read mid-redraw is not what stays on screen: settle further, then read again.
            self.camera.settle(self.recheck_quiet)
            health = self.camera.focal_health()
        problems = self.health.problems(health)
        dead = [p for p in problems if p.startswith('Focal inactive')]
        if dead:
            raise Died(dead[0])
        # A counter that rose is charged to the next recorded node, whichever press raised it. A problem that
        # holds across presses is recorded once, with a screenshot taken where it was first seen.
        for problem in problems:
            if problem in self._seen:
                continue
            self._seen.add(problem)
            self._shots += 1
            shot = self.shot(f'problem-{self._shots}')
            self.pending.append(f'{problem} [after {description}; {shot}]')
        self._seen &= set(problems)

    def press(self, key, until, description):
        """Press a key and wait for `until(snapshot)`; False means no effect is expected."""
        timeout = None
        wait = False if until is False else (lambda: self._satisfied(until))
        try:
            self.camera.press(key, until=wait, description=description)
        except (TimeoutError, RuntimeError) as error:
            if unanswered_request(error):
                where = f'{list(self.row[1])} {self.row[2]!r}' if self.row else 'no row'
                raise CameraLost(f'camera stopped answering at {self.row[0] if self.row else ""} {where}, '
                           f'pressing {key} for {description}: {error}')
            timeout = error
        self._check_health(description, closing_ok=key == self.keys.ok)
        if self.snap() is None:
            raise Died(f'Focal page closed after {key}: {description}')
        if timeout is not None:
            raise CheckFailed(f'no response to {key}: {description}')
        return self.snap()

    def _satisfied(self, until):
        try:
            current = self.snap()
        except UsbRequestTimeout:
            raise
        except Exception:
            return False
        return current is not None and bool(until(current))

    def shot(self, name):
        try:
            path = self.output / 'screens' / f'{name}.png'
            path.parent.mkdir(parents=True, exist_ok=True)
            self.camera.capture().save(str(path))
            return str(path.relative_to(self.output))
        except UsbRequestTimeout:
            raise
        except Exception as error:
            self.log(f'screenshot failed for {name}: {error}')
            return None

    def record(self, result, name):
        result.screenshot = self.shot(name)
        self.results.append(result)
        self._journal.write(json.dumps(asdict(result)) + '\n')
        self._journal.flush()
        self.log(f'{result.status} {result.tab} {list(result.path)} {result.label!r} '
                 f'{result.kind} {result.reason} ({result.seconds:.0f}s)')

    # Navigation

    def open_menu(self):
        if self.snap() is None:
            self.camera.press(self.keys.ok, until=lambda: self._satisfied(lambda s: s.tab_count > 0),
                              description='the menu to open')
        self.health = HealthBaseline(self.camera.focal_health())
        return self.snap()

    def focus_row(self, index):
        current = self.snap()
        count = current.item_count
        while current.focus != index:
            forward = (index - current.focus) % count
            key, step = (self.keys.down, 1) if forward <= count - forward else (self.keys.up, -1)
            target = (current.focus + step) % count
            current = self.press(key, lambda s, t=target: s.focus == t, f'row {target}')
        return current

    def select_tab(self, target):
        current = self.snap()
        if current.tab == target:
            return current
        count = current.tab_count
        forward = (target - current.tab) % count
        steps = forward if forward <= count - forward else forward - count
        dial = self.keys.tab_dial
        if dial and hasattr(self.camera, 'turn_dial'):
            try:
                self.camera.turn_dial(dial, steps, until=lambda: self._satisfied(lambda s: s.tab == target),
                                      description=f'tab {target}')
                self._check_health()
                return self.snap()
            except (TimeoutError, RuntimeError) as error:
                if unanswered_request(error):
                    raise
                self._check_health()
                current = self.snap()
        if not current.rail_focused:
            current = self.press(self.keys.rail_in, lambda s: s.rail_focused, 'the tab rail focus')
        key = self.keys.down if forward <= count - forward else self.keys.up
        while current.tab != target:
            current = self.press(key, lambda s, c=current.tab: s.tab != c, 'the next tab')
        return self.press(self.keys.rail_out, lambda s: not s.rail_focused, 'the rows focus')

    def go_to(self, tab, path, focus):
        """Open the menu and descend `path` (row indices from the tab root), ending on row `focus`."""
        self.open_menu()
        self.select_tab(tab)
        for depth, index in enumerate(path):
            self.focus_row(index)
            self.press(self.keys.ok, lambda s, d=depth: s.depth > d, f'page {index}')
        self.focus_row(focus)

    def recover(self, tab, path, focus, reason):
        self.deaths += 1
        if self.deaths > self.max_deaths:
            raise RuntimeError(f'giving up after {self.max_deaths} reboots: {reason}')
        self.log(f'recovering after: {reason}')
        if self.reboot is None:
            raise Died(f'no reboot available: {reason}')
        self.camera = self.reboot(self.camera)
        self.go_to(tab, path, focus)

    # Crawl

    def crawl(self):
        self.open_menu()
        tabs = self.snap().tab_count
        wanted = range(tabs)
        for index in wanted:
            label = self.tab_label(index)
            if self.tab_filter is not None and index not in self.tab_filter and label not in self.tab_filter:
                continue
            self.crawl_tab(index, label)
        self._journal.close()
        return self.summary()

    def tab_label(self, index):
        entry = self.tree.tab(index) if self.tree else None
        return entry['tab'] if entry else f'tab{index}'

    def crawl_tab(self, index, label):
        try:
            self.select_tab(index)
        except (Died, CheckFailed) as error:
            self.recover(index, (), 0, str(error))
        current = self.snap()
        self.tab_title = text_of(current.title)
        self.crawl_page(index, label, (), top=True)
        # Back on the first row of the tab; the next tab is chosen from here.

    def crawl_page(self, tab, label, path, top=False):
        """Walk every row of the open page. Returns when focus has wrapped to row 0."""
        page = self.snap()
        count = page.item_count
        start = time.monotonic()
        issues = []
        key = (label, path)
        self._used[key] = set()
        if count < 1:
            issues.append('page has no rows')
        if top and not text_of(page.title).strip():
            issues.append('tab shows no title')
        if top:
            tab_result = NodeResult(label, path, self.tab_title, 'tab', FAIL if issues else PASS,
                                    '; '.join(issues), seconds=time.monotonic() - start,
                                    detail=dict(item_count=count, title=text_of(page.title)))
            self.charge(tab_result)
            self.record(tab_result, f'{label}-root')
        for i in range(count):
            if not self.selected(path + (i,)):
                self.skip_unselected(label, path + (i,))
                self.step_down(tab, path, i, count)
                continue
            self.visit_row(tab, label, path, i)
            self.step_down(tab, path, i, count)

    def selected(self, path):
        """Whether the row at `path` is crawled: no selection means every row; otherwise a row is crawled when
        it lies on the way to a selected path, is one, or lies under one."""
        if self.row_paths is None:
            return True
        return any(path[:len(chosen)] == chosen or chosen[:len(path)] == path for chosen in self.row_paths)

    def skip_unselected(self, label, path):
        page = self.snap()
        result = NodeResult(label, path, text_of(page.focused_label), 'unselected', SKIP, 'not selected for this run')
        self.results.append(result)
        self._journal.write(json.dumps(asdict(result)) + '\n')
        self._journal.flush()
        self.log(f'{result.status} {label} {list(path)} {result.label!r} {result.reason}')

    def step_down(self, tab, path, i, count):
        if count == 1:
            return
        want = (i + 1) % count
        try:
            self.press(self.keys.down, lambda s: s.focus == want and s.depth == len(path), f'row {want}')
        except (Died, CheckFailed) as error:
            self.recover(tab, path, want, f'DOWN from row {i}: {error}')

    def visit_row(self, tab, label, path, i):
        started = time.monotonic()
        page = self.snap()
        row_label = text_of(page.focused_label)
        node = None
        if self.tree is not None:
            parent = self._stock.get((label, path), path)
            used = self._used.setdefault((label, path), set())
            node = self.tree.match(label, parent, row_label, i, used)
            if node is not None:
                used.add(tuple(node['path']))
                self._stock[(label, path + (i,))] = tuple(node['path'])
        kind = node['ok_action'] if node else ('mod' if self.tree is not None else 'unknown')
        self.row = (label, path + (i,), row_label)
        self.log(f'start {label} {list(path + (i,))} {row_label!r} {kind}')
        result = NodeResult(label, path + (i,), row_label, kind, PASS)
        name = f'{label}-{"_".join(map(str, path + (i,)))}'
        try:
            self.act(result, page, node, tab, label, path, i)
        except Died as error:
            result.status, result.reason = FAIL, f'Focal died: {error}'
            result.seconds = time.monotonic() - started
            self.record_dead(result, name)
            self.recover(tab, path, i, str(error))
            return
        except CheckFailed as error:
            result.status, result.reason = FAIL, str(error)
        result.seconds = time.monotonic() - started
        self.charge(result)
        self.record(result, name)
        try:
            self.resync(page)
        except (Died, CheckFailed) as error:
            self.recover(tab, path, i, f'could not return to row {i}: {error}')

    def charge(self, result):
        if self.pending:
            result.status = FAIL
            result.reason = '; '.join(filter(None, [result.reason, *self.pending]))
            self.pending = []

    def record_dead(self, result, name):
        self.results.append(result)
        self._journal.write(json.dumps(asdict(result)) + '\n')
        self._journal.flush()
        self.log(f'FAIL {result.tab} {list(result.path)} {result.label!r} {result.reason}')

    def resync(self, page):
        """BACK out of anything left open so the crawl is on the same row of the same page."""
        for _ in range(4):
            current = self.snap()
            if (current.depth == page.depth and current.tab == page.tab and current.focus == page.focus
                    and self.camera.page_kind() == 'rows'):
                return
            if current.depth == page.depth and self.camera.page_kind() == 'rows':
                self.focus_row(page.focus)
                return
            self.press(self.keys.back, lambda s: True, 'BACK to the page')
        raise CheckFailed('could not return to the page')

    def act(self, result, page, node, tab, label, path, i):
        depth = int(page.depth)
        value = text_of(page.focused_value)
        if depth >= self.max_depth:
            result.status, result.reason = SKIP, 'depth limit'
            return
        if node and node['ok_action'] in SKIPPED_KINDS:
            result.status, result.reason = SKIP, SKIPPED_KINDS[node['ok_action']]
            return
        if USB_SESSION.search(result.label or ''):
            result.status, result.reason = SKIP, 'disconnects the USB session'
            return
        if INTERNAL_WRITE.search(' '.join(x for x in [result.label, *((node or {}).get('path_labels') or [])] if x)):
            result.status, result.reason = SKIP, 'writes internal flash or boot code'
            return
        if DESTRUCTIVE.search(result.label or '') or (node and DESTRUCTIVE.search(
                ' '.join(x for x in node.get('path_labels', []) if x))):
            result.status, result.reason = SKIP, 'destructive or wireless row'
            return
        if page.focused_dimmed:
            self.check_dimmed(result, page, tab, path, i)
            return
        injected = self.injected_keys()
        now, timeout = self.press_open(page, value)
        if now is None:
            self.check_handoff(result, tab, path, i, injected)
            return
        if timeout is not None and not self._opened(now, page, value):
            result.detail['observed'] = 'nothing'
            raise CheckFailed('OK on a row Focal shows enabled did nothing')
        observed = self.observe(now, page, value)
        result.detail['observed'] = observed
        if observed == 'picker':
            self.check_picker(result, page)
        elif observed == 'page':
            self.check_page(result, tab, label, path, i, page)
        elif observed == 'editor':
            self.check_editor(result, page)
        elif observed == 'keyboard':
            self.check_keyboard(result, page)
        elif observed == 'toggle':
            self.check_toggle(result, page, value)

    def press_open(self, before, value):
        """OK on an enabled row; waits until it opens something or Focal's page closes (a hand-off).
        Returns (snapshot or None, the timeout when neither happened)."""
        timeout = None

        def done():
            try:
                current = self.snap()
            except UsbRequestTimeout:
                raise
            except Exception:
                return False
            return current is None or self._opened(current, before, value)

        try:
            self.camera.press(self.keys.ok, until=done, description='OK to open the row')
        except (TimeoutError, RuntimeError) as error:
            if unanswered_request(error):
                raise
            timeout = error
        self._check_health('OK to open the row', closing_ok=True)
        return self.snap(), timeout

    def stock_outcome(self):
        """closed, stock-screen or None (unobservable) once Focal's page is gone, from the camera's stock state."""
        state = getattr(self.camera, 'stock_state', None)
        if state is None or self.rec_state is None:
            return None
        return 'closed' if state() == self.rec_state else 'stock-screen'

    # A hand-off is at least a move into the tab and stock's OK: two keys, each a press and a release.
    MIN_HANDOFF_INJECTED = 4

    def injected_keys(self):
        """The count of keys the hand-off has injected into stock's menu, or None when unobservable."""
        count = getattr(self.camera, 'injected_keys', None)
        return None if count is None else count()

    def stock_outcome_after_handoff(self, injected=None):
        """Focal's hand-off closes its page, then walks stock's menu to the row with injected keys, which a
        camera key would cancel: wait until stock has been still, then read what it shows. A row whose stock
        OK leaves the UI mode and menu flag as in REC (a live-view selector, an action that runs) reads as
        'stock-action' when the walk injected keys through its last OK: the hand-off ran and ended in REC."""
        wait = getattr(self.camera, 'wait_stock_still', None)
        if wait is not None:
            wait()
        outcome = self.stock_outcome() or 'closed'
        now = self.injected_keys()
        if (outcome == 'closed' and injected is not None and now is not None
                and now - injected >= self.MIN_HANDOFF_INJECTED):
            return 'stock-action'
        return outcome

    def check_handoff(self, result, tab, path, i, injected=None):
        """OK made Focal's page vanish: Focal hands the row to stock. The hand-off must reach a stock screen or
        run a stock action; a closed menu with neither is the failure."""
        observed = self.stock_outcome_after_handoff(injected)
        result.detail['observed'] = observed
        if observed == 'stock-action':
            result.reason = 'handed off to a stock action'
        elif observed == 'closed':
            result.status, result.reason = FAIL, 'OK closed the menu with no stock screen'
        else:
            result.reason = 'handed off to a stock screen'
        self.leave_stock_screen(tab, path, i)

    def leave_stock_screen(self, tab, path, i):
        """BACK out of a stock screen to REC, then reopen the menu on the row."""
        for _ in range(6):
            if self.stock_outcome() in (None, 'closed'):
                break
            self.camera.press(self.keys.back, until=False, description='BACK out of the stock screen')
        self.go_to(tab, path, i)

    def _opened(self, s, before, value):
        return (s.popup_open or s.editor_open or s.depth > before.depth
                or text_of(s.focused_value) != value or self.camera.page_kind() == 'keyboard')

    def observe(self, now, before, value):
        if now.popup_open:
            return 'picker'
        if self.camera.page_kind() == 'keyboard':
            return 'keyboard'
        if now.editor_open or self.camera.page_kind() == 'editor':
            return 'editor'
        if now.depth > before.depth:
            return 'page'
        return 'toggle'

    def check_dimmed(self, result, page, tab, path, i):
        """A row Focal shows dimmed: OK must leave the page, its focus and the row's value as they were."""
        value = text_of(page.focused_value)
        result.detail['dimmed'] = True
        self.camera.press(self.keys.ok, until=False, description='OK on a dimmed row')
        self._check_health('OK on a dimmed row', closing_ok=True)
        now = self.snap()
        if now is None:
            result.detail['observed'] = self.stock_outcome_after_handoff()
            self.leave_stock_screen(tab, path, i)
            raise CheckFailed('a row Focal shows dimmed responded to OK: it left the menu')
        if (now.popup_open or now.editor_open or now.depth != page.depth
                or text_of(now.focused_value) != value or self.camera.page_kind() != 'rows'):
            result.detail['observed'] = self.observe(now, page, value)
            raise CheckFailed('a row Focal shows dimmed responded to OK')
        result.detail['observed'] = 'refused'
        result.reason = 'dimmed: OK ignored'

    def check_editor(self, result, page):
        now = self.snap()
        if not text_of(now.title) and not text_of(now.focused_label):
            raise CheckFailed('editor is open but shows no text')
        result.detail['editor_title'] = text_of(now.title)
        self.press(self.keys.back, lambda s: not s.editor_open, 'the editor to close')
        self.expect_restored(page, 'editor')

    def check_keyboard(self, result, page):
        """Focal's text keyboard is up: BACK must cancel it and restore the page."""
        result.detail['observed'] = 'keyboard'
        self.press(self.keys.back, lambda s: self.camera.page_kind() != 'keyboard', 'the keyboard to close')
        self.expect_restored(page, 'keyboard')

    def expect_restored(self, before, what):
        after = self.snap()
        changed = parent_drift(before, after)
        if changed or self.camera.page_kind() != 'rows':
            raise CheckFailed(f'BACK from the {what} did not restore the parent: {changed}')

    def check_toggle(self, result, page, value):
        now = self.snap()
        if text_of(now.focused_value) == value:
            raise CheckFailed('OK changed nothing')
        self.press(self.keys.ok, lambda s: text_of(s.focused_value) == value, 'the toggle to restore')
        result.reason = f'toggled {value!r} and restored'

    def check_page(self, result, tab, label, path, i, parent):
        child = self.snap()
        problems = []
        if child.depth != parent.depth + 1:
            problems.append(f'depth {parent.depth} -> {child.depth}')
        if child.item_count < 1 or not text_of(child.title):
            problems.append('child page is empty')
        if problems:
            raise CheckFailed('; '.join(problems))
        self.crawl_page(tab, label, path + (i,))
        self.press(self.keys.back, lambda s: s.depth == parent.depth, 'BACK to the parent')
        self.expect_restored(parent, 'page')

    # Pickers

    def walk_choices(self, count):
        """DOWN through the open picker until focus wraps to where it started. Focal skips the choices it
        will not take, so the walk is the reachable choices in DOWN order. Returns (order, labels, problems)."""
        opened = self.snap()
        start = position = int(opened.popup_focused)
        order, labels, problems = [position], {position: text_of(opened.popup_focused_label)}, []
        if count < 2:
            return order, labels, problems
        self.disabled_seen = []
        for _ in range(count):
            try:
                now = self.press(self.keys.down, lambda s, p=position: s.popup_focused != p,
                                 f'DOWN from choice {position}')
            except CheckFailed:
                if len(order) == 1 and self.only_choice_enabled(position, count):
                    return order, labels, problems
                raise
            position = int(now.popup_focused)
            if position == start:
                return order, labels, problems
            if position in labels:
                problems.append(f'DOWN came back to choice {position}, not to the first focused choice {start}')
                return order, labels, problems
            order.append(position)
            labels[position] = text_of(now.popup_focused_label)
        problems.append(f'DOWN did not wrap to choice {start} within {count} presses')
        return order, labels, problems

    def only_choice_enabled(self, position, count):
        """DOWN did not move focus off the first choice: true only when the reader shows every other choice
        disabled (recorded in `disabled_seen`). A reader that cannot tell leaves the failure to the caller."""
        reader = getattr(self.camera, 'disabled_choices', None)
        disabled = reader() if reader else None
        if disabled is None:
            return False
        others = [k for k in range(count) if k != position]
        if not others or any(k not in disabled for k in others):
            return False
        self.disabled_seen = others
        return True

    def focus_choice(self, target, count):
        """DOWN in the open picker until choice `target` is focused."""
        now = self.snap()
        for _ in range(count):
            if int(now.popup_focused) == target:
                return now
            now = self.press(self.keys.down, lambda s, p=int(now.popup_focused): s.popup_focused != p,
                             f'DOWN toward choice {target}')
        if int(now.popup_focused) != target:
            raise CheckFailed(f'DOWN never reached choice {target}')
        return now

    def open_picker(self):
        if not self.snap().popup_open:
            self.press(self.keys.ok, lambda s: s.popup_open, 'the picker to reopen')
        return self.snap()

    @staticmethod
    def popup_signature(s):
        """What the open picker shows: a paging row replaces the list, so one of these changes."""
        return (int(s.popup_count), int(s.popup_focused), int(s.popup_current), text_of(s.popup_focused_label))

    def choose(self, page, target, count):
        """Focus choice `target` of the open picker and press OK. A choice that opens its own page (a
        page-picker) is entered and left with BACK. A paging row (PREV, NEXT) keeps the picker open on
        other choices. Returns (child page's snapshot or None, whether the picker paged)."""
        now = self.focus_choice(target, count)
        shown = self.popup_signature(now)
        now = self.press(self.keys.ok, lambda s: not s.popup_open or self.popup_signature(s) != shown,
                         f'choice {target} to apply or to page')
        if now.popup_open:
            return None, True
        if now.depth <= page.depth:
            return None, False
        self.press(self.keys.back, lambda s: s.depth == page.depth, 'BACK to the parent')
        self.expect_restored(page, 'page-picker')
        return now, False

    def picker_page(self, pages, problems, count, current):
        """The record of the picker's shown choices, walked once; `pages` is keyed by the choice captions."""
        order, labels, walked = self.walk_choices(count)
        problems.extend(walked)
        key = (count, tuple(labels[k] for k in sorted(labels)))
        if key not in pages:
            empty = [k for k in order if not labels[k].strip()]
            if empty:
                problems.append(f'{len(empty)} of {len(order)} choices show no caption: {empty[:8]}')
            pages[key] = dict(count=count, order=order, labels=labels, number=len(pages),
                              skip={current} if 0 <= current < count else set())
        return key

    def locate_page(self, pages, problems, here):
        """The key of the page the reopened picker shows: `here` when its count and focused caption agree."""
        now = self.snap()
        known = pages[here]
        focused = int(now.popup_focused)
        if (int(now.popup_count) == known['count'] and known['labels'].get(focused) == text_of(now.popup_focused_label)):
            return here
        return self.picker_page(pages, problems, int(now.popup_count), int(now.popup_current))

    def go_to_page(self, pages, edges, problems, here, goal, page):
        """Press the paging rows recorded in `edges` until the picker shows page `goal`."""
        for _ in range(len(pages) + 2):
            self.open_picker()
            here = self.locate_page(pages, problems, here)
            if here == goal:
                return here
            hop = self.page_route(edges, here, goal)
            if hop is None:
                raise CheckFailed(f'no paging row leads back to picker page {pages[goal]["number"]}')
            _, paged = self.choose(page, hop, pages[here]['count'])
            if not paged:
                raise CheckFailed(f'paging row {hop} applied a choice instead of showing another page')
            here = self.locate_page_after_paging(pages, problems)
        raise CheckFailed(f'no route to picker page {pages[goal]["number"]} within {len(pages) + 2} paging hops '
                          f'across {len(pages)} known pages')

    def locate_page_after_paging(self, pages, problems):
        now = self.snap()
        return self.picker_page(pages, problems, int(now.popup_count), int(now.popup_current))

    @staticmethod
    def page_route(edges, here, goal):
        """The first paging row on a shortest recorded route from page `here` to page `goal`, or None."""
        seen, queue = {here}, [(here, None)]
        while queue:
            at, first = queue.pop(0)
            for (src, row), dst in edges.items():
                if src == at and dst not in seen:
                    if dst == goal:
                        return first if first is not None else row
                    seen.add(dst)
                    queue.append((dst, first if first is not None else row))
        return None

    MAX_PICKER_PAGES = 16

    @staticmethod
    def picker_unsettled(pages, steps):
        last = [list(key[1]) for key in list(pages)[-3:]]
        shown = {}
        for count, captions in pages:
            shown.setdefault(count, set()).add(captions)
        note = ''.join(f'; {len(sets)} caption sets seen for {count} choices'
                       for count, sets in sorted(shown.items()) if len(sets) > 1)
        raise CheckFailed(f'picker did not settle: {len(pages)} distinct pages after {steps} presses; '
                          f'last pages: {last}{note}')

    def check_picker(self, result, page):
        opened = self.snap()
        count, original = opened.popup_count, int(opened.popup_current)
        if count < 1:
            self.press(self.keys.back, lambda s: not s.popup_open, 'the picker to close')
            raise CheckFailed('empty choice list')
        problems, pages, edges = [], {}, {}
        first = self.picker_page(pages, problems, count, -1)
        order, labels = pages[first]['order'], pages[first]['labels']
        result.detail['choices'] = [labels[k] for k in order]
        result.detail['reachable'] = order
        if self.disabled_seen:
            result.detail['disabled'] = list(self.disabled_seen)
        unheld = original == count  # nothing held or recalled: a valid state that no choice restores
        result.detail['unheld'] = unheld
        if not 0 <= original <= count:
            result.detail['original'] = original
            self.press(self.keys.back, lambda s: not s.popup_open, 'the picker to close')
            self.expect_restored(page, 'picker')
            raise CheckFailed(f'picker current choice {original} is outside its {count} choices; not exercised')
        pages[first]['skip'] = {original}
        original_value = text_of(page.focused_value)
        if unheld:
            # The row may show a choice the picker does not hold (SELECT CUSTOM SETTING shows the custom
            # setting recalled last): choose that one last, after another choice moved the value away.
            pages[first]['order'] = sorted(order, key=lambda k: labels[k] == original_value)
        total = len(order) - (0 if unheld else 1)
        applied, children, before, done, here, navigated = {}, {}, original_value, set(), first, set()
        if total < 1:
            self.press(self.keys.back, lambda s: not s.popup_open, 'the picker to close')
            result.reason = 'single enabled choice'
        steps = 0
        while total >= 1:
            steps += 1
            budget = 2 * sum(r['count'] for r in pages.values()) + 10
            self.log(f'picker {self.row[0] if self.row else ""} step {steps}/{budget}: {len(pages)} page keys')
            if steps > budget or len(pages) > self.MAX_PICKER_PAGES:
                self.picker_unsettled(pages, steps)
            self.open_picker()
            here = self.locate_page(pages, problems, here)
            record = pages[here]
            todo = [k for k in record['order'] if k not in record['skip'] and (here, k) not in done]
            if not todo:
                # Every choice here was pressed; continue on a page whose choices are still unpressed.
                goal = next((key for key, r in pages.items() if any(
                    k not in r['skip'] and (key, k) not in done for k in r['order'])), None)
                if goal is None:
                    break
                here = self.go_to_page(pages, edges, problems, here, goal, page)
                continue
            target = todo[0]
            done.add((here, target))
            child, paged = self.choose(page, target, record['count'])
            if paged:
                # OK on a paging row is navigation: the picker stays open and shows other choices.
                arrived = self.locate_page_after_paging(pages, problems)
                if arrived == here:
                    problems.append(f'choice {target} kept the picker open on the same choices')
                edges[(here, target)] = arrived
                navigated.add((record['number'], target))
                here = arrived
                continue
            value = text_of(self.snap().focused_value)
            label = target if record['number'] == 0 else f'{record["number"]}:{target}'
            if child is not None:
                # OK on a page-picker choice opens that choice's page instead of applying it.
                children[label] = text_of(child.title)
                if child.item_count < 1 or not text_of(child.title):
                    problems.append(f'choice {target} opened an empty page')
                continue
            applied[label] = value
            # Reopen on the applied choice: the held index says what was chosen even for an icon-only row
            # whose caption reads the same before and after.
            held = int(self.open_picker().popup_current)
            here = self.locate_page(pages, problems, here)
            if 0 <= held < record['count']:
                if held != target:
                    problems.append(f'choice {target} was not selected: the picker holds choice {held}')
            elif value == before and not (unheld and total == 1 and value == record['labels'][target]):
                # An unheld picker's one enabled choice cannot move the value off itself: the row showing
                # its caption after OK is the check (AF RANGE LIMITER > CUSTOM, OK).
                problems.append(f'choice {target} did not change the value {before!r}, and the picker '
                                f'holds no readable choice index ({held} of {record["count"]}); cannot verify the choice')
            before = value
        result.detail.update(applied=applied, original=original_value)
        if len(pages) > 1 or navigated:
            result.detail['picker_pages'] = len(pages)
            result.detail['paging_rows'] = sorted(f'{n}:{t}' for n, t in navigated)
        if children:
            result.detail['page_picker'] = children
        if total >= 1 and unheld:
            result.reason = 'unheld: chose every value (nothing to restore)'
            if self.snap().popup_open:
                self.press(self.keys.back, lambda s: not s.popup_open, 'the picker to close')
        elif total >= 1:
            self.open_picker()
            here = self.locate_page(pages, problems, here)
            here = self.go_to_page(pages, edges, problems, here, first, page)
            self.open_picker()
            self.choose(page, original, pages[first]['count'])
            restored = text_of(self.snap().focused_value)
            if restored != original_value:
                problems.append(f'value {original_value!r} restored as {restored!r}')
            result.reason = (f'applied {len(applied)} choices and restored' if applied else
                             f'opened the page of {len(children)} choices and BACK restored the parent')
        self.expect_restored(page, 'picker')
        if problems:
            raise CheckFailed('; '.join(problems))

    # Report

    def summary(self):
        counts = {}
        for r in self.results:
            counts[r.status] = counts.get(r.status, 0) + 1
        report = dict(counts=counts, deaths=self.deaths, health_start=self.health.start,
                      nodes=[asdict(r) for r in self.results])
        (self.output / 'report.json').write_text(json.dumps(report, indent=1))
        return report


def crawl(camera, output, **options):
    """Crawl the open (or openable) menu of `camera` into `output`; returns the report dict."""
    return Crawler(camera, output, **options).crawl()
