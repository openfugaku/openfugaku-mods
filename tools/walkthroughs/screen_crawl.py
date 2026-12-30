"""A read-only screen crawl of FujiMod's menus, Q and the REC key overlays, with one PNG per screen.

The crawl presses keys and reads memory, nothing else, so the same walk runs in the emulator and over
debug USB on a camera (`tools/walkthroughs/screen_crawl_usb.py`). It never applies a choice:

- A Focalized UI row is opened only when the menu's own observation
  (`struct Focalized_MenuObservation`, tools/focalized_ui/observation.py) lists it as an enabled page,
  link or list value. Toggles, commands, info rows and rows that run an action are never pressed.
- A list is opened with MENU/OK and closed with DISP/BACK, which cancels it.
- Q is opened, its tiles are focused with the selector (focus moves, no value changes) and DISP/BACK
  closes it. The command dial, which changes a Q value, is never turned.
- A REC key overlay (the selector's and DRIVE's pickers) is opened and closed with DISP/BACK.

After every press the menu's applied-choice counter (`applied_count`) must not move; if it does the
crawl stops (`WriteDetected`). On a camera this is the guard that a press changed nothing.

Every screen is saved as `screens/<name>.png`, the frame buffer the LCD scans out (the facts'
`framebuffer` layout), named by place, not by order: the menu tab, the page's row path and the scroll
position, or the Q tile or REC key. Names come from the menu's labels, so an emulator crawl and a
camera crawl of the same build name the same screens and `screen_diff.py` pairs them. `crawl.json`
lists each screen with what the observation said when it was captured.
"""
from tools.walkthroughs.card_json import card_json
from dataclasses import asdict, dataclass, field
import hashlib
import json
from pathlib import Path
import re
import time
from typing import Optional, Protocol

from tools.focalized_ui import observation as menu_observation
from tools.walkthroughs.menu_crawl import DESTRUCTIVE

SESSION_OPEN = 2  # FOCALIZED_SESSION_OPEN (emulator/viewer/x70_110/focalized_ui_menu.py)
APP_MENU, APP_Q = 1, 2  # Focalized_sessionAppChoice
STATUS_MASK, TOGGLE, RUNS, KIND_MASK, KIND_SHIFT = 0x03, 0x04, 0x08, 0x70, 4
KIND_NAMES = ('page', 'group', 'value', 'command', 'info', 'link')
OPENS_PAGE = {menu_observation.KIND_PAGE, menu_observation.KIND_LINK}
# The REC keys crawled by default. UP, RIGHT and DRIVE open a list over live view. DOWN starts focus
# area placement on X70 1.10 and X-E2S 1.11, a screen with no list or menu flags whose arrows move the
# focus area: the crawl captures it and leaves it with a shutter half-press (`rec_stock_screen`).
REC_OVERLAY_KEYS = ('up', 'down', 'right', 'drive')


class Device(Protocol):
    """Keys and memory reads. `press` sends one native key by its logical name (the body catalog's
    `inputs.bindings`); `wait` returns whether `predicate` held within `seconds`; `capture` saves the
    displayed frame buffer as a PNG and returns what it recorded."""
    def read(self, address: int, size: int) -> bytes: ...
    def press(self, key: str) -> None: ...
    def wait(self, predicate, description: str, seconds: float) -> bool: ...
    def settle(self, seconds: float) -> None: ...
    def capture(self, path: Path) -> dict: ...
    def stock_menu(self) -> dict: ...
    def menu_active(self) -> bool: ...


# Crawl order: MENU, the REC key lists, then Q.
PARTS = ('menu', 'rec', 'q')

# Screens Focal draws (while its app runs): their capture waits for a frame presented after the last key press.
FOCAL_KINDS = {'page', 'list', 'live-picker', 'q'}

OPEN_SETTLE = 1.5  # seconds before the first capture after MENU or Q opens Focal's app

MID_WRITE = object()  # Crawl.peek met the menu writing its observation


class WriteDetected(RuntimeError):
    """The menu applied a choice: the crawl is no longer read-only."""


class Stalled(RuntimeError):
    """The camera stopped answering: the emulator's wait stalled or a USB exchange failed."""


class Lost(RuntimeError):
    """A press did not reach the screen the crawl expected."""


@dataclass
class Screen:
    name: str
    kind: str
    title: str = ''
    label: str = ''
    tab: int = -1
    depth: int = 0
    detail: dict = field(default_factory=dict)
    capture: dict = field(default_factory=dict)


def slug(text):
    text = menu_observation.text(text) if not isinstance(text, str) else text
    text = re.sub(r'[^0-9a-z]+', '-', text.lower()).strip('-')
    return text[:40] or 'blank'


class Memory:
    """`read_memory` for tools/focalized_ui/observation.py over a Device."""
    def __init__(self, device):
        self.device = device

    def read_memory(self, address, size, core=0):
        return self.device.read(address, size)


class Crawl:
    def __init__(self, device, symbols, output, *, grid=None, q_menu_code=None, rec_keys=REC_OVERLAY_KEYS,
                 parts=PARTS, tabs=None, skip=None, plan=None, max_depth=6, press_budget=6000, seconds=4.0, log=print):
        self.device, self.symbols, self.output = device, symbols, Path(output)
        self.grid, self.q_menu_code, self.rec_keys = grid, q_menu_code, tuple(rec_keys)
        self.parts, self.tab_filter, self.max_depth = tuple(parts), tabs, max_depth
        self.skip_rows = re.compile(skip) if skip else None
        # A camera crawl opens only what an emulator crawl of the same build opened without a commit.
        self.plan = plan
        self.budget, self.seconds, self.log = press_budget, seconds, log
        self.memory = Memory(device)
        self.screens, self.skipped, self.problems, self.pages = [], [], [], []
        self.presses, self.presented_at_press, self.last_frame, self.frame_before_open = 0, None, None, None
        self.applied = None
        self.trail, self.last_press = [], None
        (self.output / 'screens').mkdir(parents=True, exist_ok=True)

    # Observation

    def word(self, name):
        return int.from_bytes(self.device.read(int(self.symbols[name]), 4), 'little')

    def app(self):
        """1 while Focal's menu app runs, 2 while it draws Q, 0 otherwise."""
        if self.word('Focalized_sessionPhase') != SESSION_OPEN:
            return 0
        return self.word('Focalized_sessionAppChoice')

    def peek(self):
        """The menu's observation while its app runs, None when it does not run, and MID_WRITE when the
        read met the menu writing it. Safe inside a wait predicate: it never waits itself."""
        if self.app() != APP_MENU:
            return None
        seen = menu_observation.read_observation(self.memory, self.symbols)
        return MID_WRITE if seen is None else seen

    def seen(self):
        """The menu's published observation while its app runs, else None."""
        # The menu writes its observation between frames: a read that met a write is read again, never
        # taken for a closed menu (MENU/OK is also OK, so reopening an open menu would apply a choice).
        for _ in range(20):
            seen = self.peek()
            if seen is not MID_WRITE:
                return seen
            self.device.settle(0.02)
        raise Lost('the menu observation stayed mid-write')

    def check_applied(self, seen, after):
        if seen is None:
            return
        if self.applied is None:
            self.applied = seen.applied_count
        elif seen.applied_count != self.applied:
            raise WriteDetected(f'the menu applied a choice after {after}: applied_count '
                                f'{self.applied} -> {seen.applied_count}, node {seen.applied_node:#x} action '
                                f'{seen.applied_action:#x} key {seen.applied_key:#x}; row '
                                f'{menu_observation.text(seen.focused_label)!r} shows '
                                f'{menu_observation.text(seen.focused_value)!r}')

    def press(self, key, until, description, *, required=True):
        """Press `key`, then wait for the observation `until(seen)` holds (None: until the menu app
        is closed). Returns the observation (or None) or raises Lost when `required`."""
        if self.presses >= self.budget:
            raise Lost(f'press budget of {self.budget} spent')
        self.presses += 1
        self.last_press = f'{key} toward {description}'
        before = self.seen()
        self.check_applied(before, 'the previous press')
        self.key(key)
        found = {}

        def ready():
            now = self.peek()
            if now is MID_WRITE:
                return False
            if until is None:
                return now is None and self.app() == 0
            if now is None or (before is not None and now.sequence == before.sequence):
                return False
            if until(now):
                found['seen'] = now
                return True
            return False
        ok = self.device.wait(ready, description, self.seconds)
        now = found.get('seen') if until is not None else None
        self.check_applied(self.seen(), f'{key} ({description})')
        if not ok and required:
            raise Lost(f'{key} did not reach {description}')
        return now if ok else None

    def shot(self, name, kind, seen=None, **detail):
        path = self.output / 'screens' / f'{name}.png'
        path.parent.mkdir(parents=True, exist_ok=True)
        record = Screen(name=name, kind=kind, detail=detail)
        if seen is not None:
            record.title = menu_observation.text(seen.title)
            record.label = menu_observation.text(seen.focused_label)
            record.tab, record.depth = int(seen.tab), int(seen.depth)
        try:
            record.capture = self.still_capture(path, fresh=kind in FOCAL_KINDS and self.app() != 0)
        except Exception as error:  # a capture is evidence; a failed one is recorded, not fatal
            record.capture = dict(error=f'{type(error).__name__}: {error}')
            self.problem(name, record.capture['error'])
        self.screens.append(record)
        self.log(f'screen {name}')
        return record

    def host_status(self):
        """Focal's frame progress (focalized-ui/host.h): laid out, requested and presented counts."""
        raw = self.device.read(int(self.symbols['FM_FocalHostStatus']), 12)
        return tuple(int.from_bytes(raw[i:i + 4], 'little') for i in (0, 4, 8))

    def key(self, name):
        """Press a key, noting how many frames Focal had presented before it."""
        if 'FM_FocalHostStatus' in self.symbols:
            self.presented_at_press = self.host_status()[2]
        self.device.press(name)

    def focal_idle(self, quiet=0.15, seconds=3.0, fresh=False):
        """Focal has presented every layout it requested and requests no more for `quiet` seconds: a
        push, fade or scroll has ended. With `fresh`, it has also presented a frame since the last key
        press: right after a press Focal can be idle before it requests the new screen (the first
        SHOOTING MENU page then still showed REC). True at once when Focal does not draw."""
        if 'FM_FocalHostStatus' not in self.symbols:
            return True
        deadline = time.monotonic() + seconds * 4
        polls = max(1, round(seconds / quiet))
        for _ in range(polls):
            before = self.host_status()
            self.device.settle(quiet)
            after = self.host_status()
            drawn = not fresh or self.presented_at_press is None or after[2] != self.presented_at_press
            if after == before and after[0] == after[1] == after[2] and drawn:
                self.presented_at_press = None
                return True
            if time.monotonic() > deadline:
                break
        return False

    def still_capture(self, path, attempts=8, fresh=False, changed_within=3.0):
        """Once Focal is idle, a frame that two captures 0.1 s apart agree on, so a push or fade is not
        caught mid-way. With `fresh`, a frame equal to the previous screen's (or to the frame before
        MENU or Q opened) is waited on for up to
        `changed_within` seconds: Focal can report itself idle about a second before the first page of
        a newly opened menu reaches the frame buffer (X-E2S 1.11 emulator). One that never changes is
        kept and marked `same_as_previous`."""
        if fresh and self.frame_before_open is not None:
            # Focal's first screen after MENU or Q reached the frame buffer 0.6 to 1.2 s after Focal
            # reported it presented (X-E2S 1.11 emulator), and REC can change meanwhile (its clock).
            self.device.settle(OPEN_SETTLE)
        idle = self.focal_idle(fresh=fresh)
        current, still = self.stable_frame(path, attempts)
        waited = 0.0
        stale = {self.last_frame, self.frame_before_open} - {None}
        while fresh and current.get('sha256') in stale and waited < changed_within:
            self.device.settle(0.2)
            waited += 0.2
            current, still = self.stable_frame(path, attempts)
        record = dict(current, still_after=still, focal_idle=idle)
        if fresh and current.get('sha256') in stale:
            record['same_as_previous'] = True
        elif waited:
            record['changed_after'] = round(waited, 1)
        self.last_frame = current.get('sha256')
        if fresh:
            self.frame_before_open = None
        return record

    def note_frame_before_open(self):
        """The frame shown before MENU or Q opens Focal's app: its first screen must differ from it."""
        self.frame_before_open = self.device.capture(self.output / 'before-open.png').get('sha256')

    def stable_frame(self, path, attempts):
        previous = self.device.capture(path)
        for attempt in range(attempts):
            self.device.settle(0.1)
            current = self.device.capture(path)
            if current.get('sha256') == previous.get('sha256'):
                return current, attempt + 2
            previous = current
        return current, None

    def problem(self, screen, problem):
        self.problems.append(dict(screen=screen, problem=problem))
        self.log(f'problem {screen}: {problem}')

    def skip(self, name, reason):
        self.skipped.append(dict(name=name, reason=reason))

    # Menu

    def open_menu(self):
        if self.seen() is None:
            if self.app() != 0 or self.device.menu_active():
                raise Lost('MENU/OK pressed only from REC')
            self.note_frame_before_open()
            self.press('menu', lambda s: s.depth >= 1 and not s.picker, 'the FujiMod menu')
        return self.seen()

    def select_tab(self, tab):
        seen = self.open_menu()
        if seen.tab == tab and not seen.rail:
            return seen
        if not seen.rail:
            seen = self.press('left', lambda s: s.rail, 'the tab rail')
        for _ in range(seen.tab_count + 1):
            if seen.tab == tab:
                break
            key = 'down' if seen.tab < tab else 'up'
            previous = seen.tab
            seen = self.press(key, lambda s, p=previous: s.tab != p, f'tab {tab}')
        if seen.tab != tab:
            raise Lost(f'tab {tab} not reached')
        return self.press('right', lambda s: not s.rail and s.tab == tab, f'tab {tab} rows')

    def crawl_menu(self):
        seen = self.open_menu()
        count, walked = seen.tab_count, set()
        for tab in range(count):
            if self.tab_filter is not None and tab not in self.tab_filter:
                continue
            try:
                seen = self.select_tab(tab)
                if self.page_key(seen) in walked:
                    continue  # a section of a list an earlier tab walked
                walked.add(self.page_key(seen))
                self.trail = [tab]
                self.walk_page(f'menu/{tab:02d}-{slug(seen.title)}', seen.depth)
            except Lost as error:
                self.problem(f'menu tab {tab}', str(error))
                self.leave_to_rec(f'menu tab {tab}')
                self.open_menu()
        self.close_menu()

    def walk_page(self, name, depth):
        """Every row of the page focused once, DOWN from where it opened; one screen per scroll
        position; rows that open a page or a list are opened and closed again."""
        seen = self.seen()
        # A page is its title and rows: on EXR II the SHOOTING MENU is one list whose sections are
        # tabs, so focus moving into the next section changes `tab`, not the page.
        page, start = self.page_key(seen), int(seen.focused_index)
        positions, visited = set(), set()
        for _ in range(menu_observation.ROWS + 1):
            seen = self.seen()
            index = int(seen.focused_index)
            if index < 0:
                self.shot(f'{name}/rows-{seen.first_visible:03d}', 'page', seen, rows=int(seen.row_count))
                return self.ended(name, 'no focusable row')
            if index in visited:
                return self.ended(name, f'focus came back to row {index}')
            visited.add(index)
            if seen.first_visible not in positions:
                positions.add(seen.first_visible)
                self.shot(f'{name}/rows-{seen.first_visible:03d}', 'page', seen,
                          rows=int(seen.row_count), first_visible=int(seen.first_visible))
            self.visit(name, depth, seen, index)
            moved = self.press('down', lambda s, i=index: s.focused_index != i or self.page_key(s) != page
                               or s.depth != depth or s.rail, f'the row after {index}', required=False)
            if moved is None:
                return self.ended(name, f'DOWN from row {index} changed nothing')
            if self.page_key(moved) != page or moved.depth != depth or moved.rail:
                # DOWN past the last row left the page (to the next tab): come back and stop.
                self.press('up', lambda s: self.page_key(s) == page and s.depth == depth and not s.rail,
                           'the page after DOWN left it')
                return self.ended(name, f'DOWN from row {index} left the page')
            if int(moved.focused_index) == start:
                return self.ended(name, f'DOWN from row {index} wrapped to row {start}')

    @staticmethod
    def page_key(seen):
        return menu_observation.text(seen.title), int(seen.row_count)

    def ended(self, name, why):
        self.pages.append(dict(name=name, ended=why))
        self.log(f'page {name}: {why}')

    def visit(self, name, depth, seen, index):
        status = seen.row_status[index]
        kind = (status & KIND_MASK) >> KIND_SHIFT
        label = menu_observation.text(seen.focused_label)
        row = f'{name}/{index:02d}-{slug(label)}'
        kind_name = KIND_NAMES[kind] if kind < len(KIND_NAMES) else str(kind)
        if self.skip_rows and self.skip_rows.search(row):
            return self.skip(row, 'skipped by --skip')
        if status & STATUS_MASK != menu_observation.STATUS_ENABLED:
            return self.skip(row, 'disabled')
        if DESTRUCTIVE.search(label):
            return self.skip(row, 'destructive: never opened')
        if self.plan is not None and row not in self.plan:
            return self.skip(row, 'not opened read-only by the emulator crawl')
        if status & RUNS:
            return self.skip(row, f'{kind_name} row runs an action')
        if kind in OPENS_PAGE:
            if depth >= self.max_depth:
                return self.skip(row, 'deeper than the crawl goes')
            return self.open_page(row, depth, index)
        if kind == menu_observation.KIND_VALUE and not status & TOGGLE:
            return self.open_list(row, depth, index)
        reason = 'toggle: OK changes it' if status & TOGGLE else f'{kind_name} row: OK runs it'
        return self.skip(row, reason)

    def back_to(self, depth, index, what):
        return self.press('back', lambda s: s.depth == depth and not s.picker and not s.editor
                          and not s.modal_dialog and s.focused_index == index, what)

    def open_page(self, row, depth, index):
        opened = self.press('ok', lambda s: s.depth != depth or s.picker or s.editor or s.modal_dialog
                            or s.live_picker, f'{row} to open', required=False)
        if opened is None:
            if self.app() != APP_MENU:
                # The row handed off to a stock screen (FOCUS AREA's placement in REC): keep it, leave
                # it with BACK, reopen the menu and come back to the row.
                self.shot(f'{row}.stock', 'stock-screen')
                self.return_to(depth, index)
                return
            return self.skip(row, 'OK opened nothing')
        self.trail.append(index)
        try:
            if opened.depth == depth + 1 and not opened.picker:
                self.walk_page(row, depth + 1)
            else:
                self.shot(f'{row}.list', 'list', opened, options=int(opened.option_count))
        finally:
            self.trail.pop()
        self.back_to(depth, index, f'the row {row} again')

    def open_list(self, row, depth, index):
        opened = self.press('ok', lambda s: s.picker or s.live_picker or s.editor or s.depth != depth
                            or s.modal_dialog or s.question, f'{row} list', required=False)
        if opened is None:
            if self.app() != APP_MENU:
                self.shot(f'{row}.stock', 'stock-screen')
                self.return_to(depth, index)
                return
            return self.skip(row, 'OK opened no list')
        kind = 'live-picker' if opened.live_picker else 'editor' if opened.editor else 'list'
        held = opened.live_key if opened.live_picker else opened.picker_current
        self.shot(f'{row}.list', kind, opened, options=int(opened.option_count),
                  focused_option=int(opened.option_index), held_key=int(held))
        self.back_to(depth, index, f'{row} closed')

    def focus_row(self, target):
        seen = self.seen()
        for _ in range(int(seen.row_count) + 2):
            if seen.focused_index == target:
                return seen
            key = 'down' if seen.focused_index < target else 'up'
            seen = self.press(key, lambda s, i=int(seen.focused_index): s.focused_index != i, f'row {target}')
        raise Lost(f'row {target} not reached')

    def return_to(self, depth, index):
        """From anywhere, back to row `index` of the page at `depth` on the current trail: REC, MENU,
        the trail's tab, then each row of the trail opened in turn."""
        # A stock screen in REC (focus area placement) leaves the menu flags clear. There MENU/OK
        # confirms the placement and DISP/BACK centers it; a shutter half-press leaves it unchanged.
        self.presses += 1
        self.key('back' if self.device.menu_active() else 'shutter_half')
        self.device.settle(1.0)
        self.leave_to_rec('a stock screen')
        seen = self.open_menu()
        for _ in range(8):
            if seen.depth <= 1 and not seen.picker:
                break
            seen = self.press('back', lambda s: s.depth < seen.depth or not s.picker, 'one level up')
        seen = self.select_tab(self.trail[0])
        for row in self.trail[1:]:
            self.focus_row(row)
            seen = self.press('ok', lambda s, d=seen.depth: s.depth == d + 1, f'row {row} reopened')
        if seen.depth != depth:
            raise Lost(f'the trail reopened depth {seen.depth}, not {depth}')
        self.focus_row(index)

    def close_menu(self):
        for _ in range(8):
            if self.seen() is None and not self.device.menu_active():
                return
            self.press('back', None, 'REC', required=False)
        self.problem('menu', 'BACK did not return to REC')

    # Q

    def q_cursor(self):
        """The focused Q tile: Focal's own Q (EXR II) publishes it; stock's Q keeps it in its cursor."""
        if self.app() == APP_Q and 'Focalized_observedQFocus' in self.symbols:
            if self.word('Focalized_observedQPage') != 0:  # FOCALIZED_Q_PAGE_ROOT
                return None
            return self.word('Focalized_observedQFocus')
        menu = self.device.stock_menu()
        if menu.get('menu_id') != self.q_menu_code or not self.device.menu_active():
            return None
        return menu['cursor']

    def crawl_q(self):
        if self.grid is None:
            return self.skip('q', 'the body catalog has no Q grid')
        for attempt in range(2):
            self.presses += 1
            self.note_frame_before_open()
            self.key('q')
            if self.device.wait(lambda: self.q_cursor() is not None, 'Q', self.seconds):
                break
            if self.app() == APP_Q and self.word('Focalized_observedQPage') != 0:
                # Q opened another page than its tiles (the assignment page, EDIT/SAVE QUICK MENU, on
                # the 0.3.0 candidate after a full menu crawl): leave it unchanged and press Q again.
                self.problem('q', f'Q opened Focal Q page {self.word("Focalized_observedQPage")}, not its tiles')
                self.shot(f'q/opened-page-{self.word("Focalized_observedQPage")}', 'q-page', None)
                self.leave_to_rec('Q page')
                continue
            break
        if self.q_cursor() is None:
            menu = self.device.stock_menu()
            self.problem('q', f'Q did not open: app {self.app()}, stock menu active {self.device.menu_active()}, '
                              f'menu id {menu.get("menu_id")}, cursor {menu.get("cursor")}')
            return
        rows, columns = self.grid['rows'], self.grid['columns']
        for tile in range(rows * columns):
            for _ in range(rows + columns):
                current = self.q_cursor()
                if current == tile or current is None:
                    break
                if current // columns != tile // columns:
                    key = 'down' if current // columns < tile // columns else 'up'
                else:
                    key = 'right' if current % columns < tile % columns else 'left'
                self.presses += 1
                self.key(key)
                self.device.wait(lambda c=current: self.q_cursor() != c, f'Q tile {tile}', self.seconds)
            if self.q_cursor() != tile:
                self.problem(f'q/tile-{tile:02d}', 'tile not reached')
                break
            self.shot(f'q/tile-{tile:02d}', 'q', None, tile=tile, app=self.app())
        self.leave_to_rec('Q')

    # REC key overlays

    def crawl_rec(self):
        for key in self.rec_keys:
            name = f'rec/{key}'
            if self.plan is not None and name not in self.plan:
                self.skip(name, 'not opened read-only by the emulator crawl')
                continue
            self.presses += 1
            self.last_press = f'{key} in REC'
            self.key(key)
            found = {}

            def opened():
                seen = self.peek()
                if seen is MID_WRITE:
                    return False
                if seen is not None and (seen.picker or seen.live_picker):
                    found['seen'] = seen
                    return True
                return self.device.menu_active() and self.device.stock_menu().get('menu_id') is not None
            if not self.device.wait(opened, f'the {key} list', self.seconds):
                if not self.rec_stock_screen(key, name):
                    self.skip(name, 'no list opened')
                    self.leave_to_rec(key)
                continue
            seen = found.get('seen')
            self.check_applied(seen, key)
            detail = dict(stock_menu_id=self.device.stock_menu().get('menu_id'))
            if seen is not None:
                detail.update(options=int(seen.option_count), live=bool(seen.live_picker))
            self.shot(name, 'rec-overlay', seen, **detail)
            self.leave_to_rec(key)
            self.check_applied(self.seen_any(), f'{key} closed')

    def rec_stock_screen(self, key, name):
        """A REC key whose stock action draws a screen with no list and no menu flags: focus area
        placement (X-E2S 1.11's default DOWN). Its selector keys move the focus area, MENU/OK confirms
        it and DISP/BACK centers it, so it is left with a shutter half-press, which changes nothing.
        False when the screen still shows REC."""
        rec = next((screen for screen in self.screens if screen.name == 'rec'), None)
        probe = self.output / 'rec-probe.png'
        try:
            current, _ = self.stable_frame(probe, 8)
        finally:
            probe.unlink(missing_ok=True)
        if rec is None or current.get('sha256') in (None, rec.capture.get('sha256')):
            return False
        placement = self.shot(name, 'stock-screen').capture.get('sha256')
        self.presses += 1
        self.key('shutter_half')
        self.device.settle(1.0)
        try:
            after, _ = self.stable_frame(probe, 8)
        finally:
            probe.unlink(missing_ok=True)
        # REC then shows the half-press's focus result, not the first REC frame.
        if after.get('sha256') in (None, placement):
            self.problem(name, 'a shutter half-press did not leave it')
        self.last_frame = after.get('sha256')
        return True

    def seen_any(self):
        """The observation whether or not the menu app is open: it keeps its counters after closing."""
        return menu_observation.read_observation(self.memory, self.symbols)

    def leave_to_rec(self, what):
        for key in ('back', 'back', 'back', 'shutter_half'):
            if not self.device.menu_active() and self.app() == 0:
                return
            self.presses += 1
            self.key(key)
            self.device.wait(lambda: not self.device.menu_active() and self.app() == 0,
                             f'REC after {what}', self.seconds)
            if key == 'shutter_half' and not self.device.menu_active() and self.app() == 0:
                # A stock list that ignores BACK (finding: after a Focal session closes) still closes
                # on a shutter half-press. MENU/OK would apply its choice.
                self.problem(what, 'BACK did not close it; a shutter half-press did')
                return
        if not self.device.menu_active() and self.app() == 0:
            return
        self.problem(what, 'neither BACK nor a shutter half-press returned to REC')

    # Run

    def run(self):
        started = time.monotonic()
        self.shot('rec', 'rec')
        error = None
        try:
            for part in PARTS:
                if part in self.parts:
                    getattr(self, f'crawl_{part}')()
        except WriteDetected as stop:
            error = f'WriteDetected: {stop}'
        except Lost as stop:
            error = f'Lost: {stop}'
        except Stalled as stop:
            error = f'Stalled: {stop}'
        except Exception as stop:
            # An unmodeled device stops a strict emulator board for good.
            if type(stop).__name__ != 'NativeError' and 'unmodeled' not in str(stop):
                raise
            error = f'Emulator: {stop} (last press: {self.last_press})'
        report = dict(schema=1, passed=error is None and not self.problems, error=error,
                      seconds=round(time.monotonic() - started, 1), presses=self.presses,
                      applied_count=self.applied, screens=[asdict(s) for s in self.screens],
                      skipped=self.skipped, pages=self.pages, problems=self.problems)
        (self.output / 'crawl.json').write_text(json.dumps(report, indent=1) + '\n')
        return report


def read_only_plan(report):
    """The rows and REC keys an emulator crawl opened: every screen's row and the rows above it. A crawl
    that committed anything stopped with `WriteDetected` and is refused."""
    if report.get('error'):
        raise ValueError(f'The emulator crawl stopped ({report["error"]}): crawl again before a camera run')
    rows = set()
    for screen in report['screens']:
        parts = re.sub(r'\.(list|stock)$', '', screen['name']).split('/')
        for end in range(2, len(parts) + 1):
            rows.add('/'.join(parts[:end]))
    return rows


# Emulator

class EmulatorDevice:
    """A booted emulator camera inside an active Guide recording: native key contacts, guest time and
    board memory reads; the capture reads the same frame buffer a camera's Remote.screen reads."""

    def __init__(self, camera):
        from emulator.viewer.native_menu import TICKS_PER_SECOND
        self.camera, self.ticks = camera, TICKS_PER_SECOND
        # Stock's navigation session word (Camera.menu_active without the Focalized UI menu): a stock list is open.
        self.active_address = camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active']

    def read(self, address, size):
        return bytes(self.camera.board.read_memory(address, size, 0))

    def press(self, key):
        if key == 'shutter_half':
            self.camera.half_press_shutter()
        else:
            self.camera.press(key, navigation=True, capture=False)

    def wait(self, predicate, description, seconds):
        try:
            self.camera.wait_until(predicate, description, seconds=seconds, track_frames=False)
            return True
        except TimeoutError:
            return False
        except RuntimeError as error:
            # The guest went idle without the predicate holding (a row that handed off to a stock
            # screen leaves the menu closed): the same answer as a timeout.
            if 'Native wait did not complete' in str(error):
                return False
            raise

    def settle(self, seconds):
        board = self.camera.board
        target = board.virtual_ticks + int(seconds * self.ticks)
        self.camera.wait_until(lambda: board.virtual_ticks >= target, 'the screen to settle',
                               until_tick=target, track_frames=False)

    def capture(self, path):
        """The graphics windows the LCD engine scans out, composed as it shows them. Stock's
        front-buffer pointer is not enough: Focalized UI programs the engine's windows itself, and
        the pointer can keep naming a screen it no longer shows (Q's LCD BRIGHTNESS tile after a REC
        list, X-E2S 1.11). `address` is the topmost window's buffer."""
        from emulator.viewer.graphics_memory import compose_graphics
        from tools.walkthroughs.display import observe_display
        shown = observe_display(self.camera, 'lcd')
        if shown is None:
            raise RuntimeError('the LCD engine scans out nothing')
        state = card_json(shown.state) if isinstance(shown.state, str) else shown.state
        windows = [plane for plane in state['graphics'] if plane['layer'] == 1 and plane.get('visible', True)]
        if not windows:
            raise RuntimeError('the LCD engine scans out no graphics window')
        image = compose_graphics(self.read, shown.width, shown.height, windows)
        image.save(Path(path))
        return dict(address=int(windows[-1]['source'], 0), sha256=hashlib.sha256(image.tobytes()).hexdigest())

    def stock_menu(self):
        from emulator.viewer.stock_menu import current_menu
        catalog = self.camera.catalog
        return current_menu(self.read, catalog.cursor_address(self.camera.symbols), catalog.cursor_layout,
                            catalog.menu_layout, root_count=catalog.data['menus']['root_count'])

    def menu_active(self):
        return bool(int.from_bytes(self.read(self.active_address, 4), 'little'))


# Camera

class UsbDevice:
    """A camera over debug USB (tools/camera_buttons.py UsbCamera): debug key events, memory reads and
    Remote.screen's frame buffer capture. Nothing is written."""

    def __init__(self, camera, catalog):
        self.camera = camera
        self.bindings = dict(catalog.data['inputs']['bindings'], shutter_half='S1')
        self.active_address = camera.active_address

    def read(self, address, size):
        if size > 1024 and hasattr(self.camera.transport, 'read_bulk'):
            # The menu observation is several KiB: one bulk transfer, not one ff80 exchange per block.
            alias = self.camera.remote.controls['uncached_alias']
            data = self.camera._run(self.camera.transport.read_bulk(address | alias, size))
            if data is not None:
                return bytes(data)
        return bytes(self.camera.read(address, size))

    def press(self, key):
        self.camera.press(self.bindings[key], settle=False)

    def wait(self, predicate, description, seconds):
        deadline = time.monotonic() + seconds
        while True:
            if predicate():
                return True
            if time.monotonic() >= deadline:
                return False
            time.sleep(0.05)

    def settle(self, seconds):
        time.sleep(seconds)

    def capture(self, path):
        shot = self.camera.screen(path)
        if shot.get('file') is None:
            raise RuntimeError(shot.get('error', 'no capture'))
        return dict(address=shot['address'], sha256=shot['sha256'], stable_content=shot.get('stable_content'),
                    read_seconds=shot.get('read_seconds'))

    def stock_menu(self):
        return self.camera.menu()

    def menu_active(self):
        return bool(int.from_bytes(self.read(self.active_address, 4), 'little'))


def check_installed(read, build, sample=4096):
    """Refuse a camera whose mod region is not this build's: the crawl reads Focal's observation at
    this build's symbol addresses. Compares the start of each section of the main region."""
    build = Path(build)
    manifest = card_json((build / 'manifest.json').read_bytes())
    region = next(r for r in manifest['regions'] if r['file'] == manifest['regions'][0]['file'])
    data = (build / region['file']).read_bytes()
    base = int(region['address'], 16)
    checked = []
    for section in region['sections']:
        if section['name'] in ('.bss', '.data', '.x70mod.shared') or not section['size']:
            continue
        size = min(sample, section['size'])
        expected = data[section['offset']:section['offset'] + size]
        if bytes(read(base + section['offset'], size)) != expected:
            raise ValueError(f'The camera does not run this build: {section["name"]} at '
                             f'{base + section["offset"]:#x} differs from {region["file"]}')
        checked.append(section['name'])
    return checked


def run_camera(build, output, emulator_report, firmware, **options):
    """Crawl a camera over debug USB, read-only, opening only what `emulator_report` opened without a
    commit. For a camera queue job."""
    from emulator.viewer.camera_catalog import CameraCatalog
    from tools import camera_buttons
    from tools.walkthroughs.inventory import Inventory
    output = Path(output)
    if (output / 'crawl.json').exists():
        raise SystemExit(f'{output} holds an earlier crawl; choose a new --out')
    plan = read_only_plan(card_json(Path(emulator_report).read_text()))
    catalog = CameraCatalog.load(firmware)
    inventory = Inventory(Path(build).resolve())
    if inventory.manifest['target'] != firmware:
        raise ValueError(f'The build targets {inventory.manifest["target"]}, not {firmware}')
    keys, _ = camera_buttons.load(firmware)
    camera = camera_buttons.UsbCamera(firmware, keys).open()
    try:
        output.mkdir(parents=True, exist_ok=True)
        checked = check_installed(camera.read, build)
        camera.to_rec()
        camera.allow(1 << 30)  # the crawl keeps its own press budget
        crawl = Crawl(UsbDevice(camera, catalog), inventory.symbols, output, plan=plan,
                      seconds=6.0, **body_options(catalog), **options)
        report = crawl.run()
        report.update(device='camera', build_check=checked, usb_presses=camera.log)
        (output / 'crawl.json').write_text(json.dumps(report, indent=1, default=str) + '\n')
        camera.to_rec()
        return report
    finally:
        camera.close()


def body_options(catalog):
    grid = getattr(catalog, 'grid', None)
    return dict(grid=grid, q_menu_code=grid['menu_code'] if grid else None)


def run_emulator(build, output, **options):
    """Boot `build` and crawl it; returns the crawl report."""
    from emulator.viewer.camera import Camera
    from fujimod.walkthroughs import Guide
    from tools.walkthroughs.inventory import Inventory
    output = Path(output)
    output.mkdir(parents=True, exist_ok=False)
    inventory = Inventory(Path(build).resolve())
    camera = Camera.open(inventory, output / 'camera')
    guide = Guide(camera, output / 'guide', identity={}, title='screen crawl')
    found = {}

    def crawl(camera, guide):
        device = EmulatorDevice(camera)
        found['report'] = report = Crawl(device, camera.symbols, output, **body_options(camera.catalog),
                                         **options).run()
        if report['error'] and report['error'].startswith('Emulator:'):
            return  # the board stopped: no illustrated step can follow
        with guide.step('Screens crawled'):
            assert report['screens']

    try:
        guide.run(crawl)
    except ValueError as error:
        if 'report' not in found:  # the guide's own bookkeeping refused a crawl that already reported
            raise
    finally:
        camera.board.close()
    return found['report']


def main(argv=None):
    import argparse
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    sub = parser.add_subparsers(dest='where', required=True)
    emulator = sub.add_parser('emulator', help='boot the build in the emulator and crawl it')
    camera = sub.add_parser('camera', help='crawl a camera running the build over debug USB (camera queue jobs)')
    camera.add_argument('--firmware', required=True)
    camera.add_argument('--emulator-report', required=True, type=Path,
                        help="the emulator crawl's crawl.json of the same build: the rows the camera may open")
    for each in (emulator, camera):
        each.add_argument('--build', required=True, type=Path, help='image build directory (its mods/)')
        each.add_argument('--out', required=True, type=Path, help='fresh ignored output directory')
        each.add_argument('--parts', nargs='+', choices=PARTS, default=PARTS)
        each.add_argument('--tabs', nargs='+', type=int, help='menu tab indices; default every tab')
        each.add_argument('--skip', help='regular expression of screen names whose row is not opened')
        each.add_argument('--rec-keys', nargs='+', default=REC_OVERLAY_KEYS, help='REC keys whose list is crawled')
    args = parser.parse_args(argv)
    options = dict(parts=args.parts, tabs=set(args.tabs) if args.tabs else None, skip=args.skip,
                   rec_keys=args.rec_keys)
    if args.where == 'emulator':
        report = run_emulator(args.build, args.out, **options)
    else:
        report = run_camera(args.build, args.out, args.emulator_report, args.firmware, **options)
    print(json.dumps(dict(passed=report['passed'], error=report['error'], screens=len(report['screens']),
                          skipped=len(report['skipped']), problems=report['problems'][:20],
                          presses=report['presses'], seconds=report['seconds']), indent=1))
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
