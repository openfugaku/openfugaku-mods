#!/usr/bin/env python3
"""Physical buttons and settings routes over debug USB, for any registered body.

The firmware registry selects the body's checked control map
(`fujimod/catalog/bodies/<body>/controls.json`), the firmware facts (debug key
events and stock input records) and the body's safety and route file
(`paths.usb_buttons` in the firmware entry). Nothing here is X-E2S code.

    camera_buttons.py table --firmware xe2s-111
    camera_buttons.py press --firmware xe2s-111 EXE_M DOWN      # prints the events
    camera_buttons.py set --firmware xe2s-111 movie-1080-24p    # prints the route
    camera_buttons.py verify --firmware xe2s-111 --out DIR      # prints the job plan
    camera_buttons.py probe --firmware xe2s-111 --out DIR       # read timings; MENU, 3 DOWN, BACK

Every command only prints unless --execute is given; --execute is for a camera
queue job. Routes navigate by the live stock menu descriptors read over USB
(emulator/viewer/stock_menu.py), the same rows the emulator walkthroughs use.
"""
import argparse
import asyncio
import contextlib
from dataclasses import dataclass
from datetime import datetime
import json
from pathlib import Path
import threading
import time

ROOT = Path(__file__).resolve().parents[1]

from tools import firmware_registry as registry  # noqa: E402
from tools import stock_facts  # noqa: E402

# X-E2S left of the LCD, top to bottom: PLAY, DRIVE (zoom in), AE (zoom out), AUTO/DEL (trash).
# The firmware names the DRIVE button's key ISO (event 38); DELETE (event 557) is AUTO/DEL.
LOGICAL = dict(drive='ISO', play='K_PLAY', menu='EXE_M', ok='EXE_M', back='DISP_B', up='UP', down='DOWN', left='LEFT', right='RIGHT')


class RouteError(RuntimeError):
    pass


@dataclass(frozen=True)
class Key:
    name: str
    event: int
    control: str
    effect: str
    side_effects: bool
    service_guard: bool
    position: bool
    record: int | None  # stock physical input record; None: body map binding only
    physical: str = ''  # the name printed on the body (the firmware's checked control data), what people read

    @property
    def label(self):
        """The physical name; the firmware key only in parentheses where it differs."""
        if self.physical == self.name:
            return self.physical
        return f'{self.physical} (firmware key {self.name}, {self.event})'

    @property
    def off(self):
        return (self.event | 0x80) & 0xffff


def _body_controls(firmware_id):
    bodies = json.loads((ROOT / 'tools/bringup/body_capabilities.json').read_text())['bodies']
    body, = (body for body in bodies.values() if firmware_id in body['firmware'])
    return json.loads((ROOT / body['controls']).read_text())['controls']


def _bindings(behavior):
    """(debug key name) for every debug_key binding in a control behavior."""
    if isinstance(behavior, dict):
        if behavior.get('kind') == 'debug_key':
            yield behavior['name']
        for value in behavior.values():
            yield from _bindings(value)
    elif isinstance(behavior, list):
        for value in behavior:
            yield from _bindings(value)


def load(firmware_id, facts=None, controls=None, safety=None):
    """The body's mapped keys and routes; arguments replace files for host tests."""
    entry = registry.load(firmware_id)
    if facts is None:
        facts = json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())['facts']
    if controls is None:
        controls = _body_controls(firmware_id)
    if safety is None:
        safety = json.loads(registry.path(entry, 'usb_buttons').read_text())
    if safety['firmware_id'] != firmware_id:
        raise ValueError('Button safety file belongs to another firmware')
    events = {row['name']: row['event'] for row in facts['debug_keys']['value']}
    plan = facts['walkthrough']['value']['boot']['probe_plan']['physical_inputs']['rows']
    records = {row['physical']: row['address'] for row in plan}
    keys = {}
    for control, item in controls.items():
        for name in _bindings(item.get('behavior')):
            if name in keys:
                continue
            if name not in events:
                raise ValueError(f'{control}: {name} is not a firmware debug key')
            # A switch or dial position is metadata of its control; a momentary
            # key's is its own.
            position = safety.get('positions', {}).get(control)
            meta = position or safety['keys'].get(name)
            if meta is None:
                raise ValueError(f'{control}: {name} has no safety metadata')
            keys[name] = Key(name, events[name], control, meta['effect'], meta['side_effects'],
                             meta.get('service_guard', False), position is not None,
                             records.get(events[name]), physical_name(control, name, safety))
    extra = set(safety['keys']) - set(keys)
    if extra:
        raise ValueError(f'Safety metadata for unmapped keys: {sorted(extra)}')
    return keys, safety['routes']


# ----- navigation over a camera with menu(), press(key) and the catalog -----
#
# Every press states what it must cause, and the route aborts at the first
# state that differs: no press is repeated without the previous one having
# moved the cursor or the list (camera runs xe2s-set-*-1, 2026-11-14, pressed
# up to 16 keys blind and left the X-E2S unresponsive).

ROUTE_PRESSES = 40

# The camera's FF80 service session is still held for a while after its last owner closes it: a segment queued
# right after a restart found it so three times on 2026-12-18 (xe2s-grain-ab), and a sitting's reopen after
# fujimod-card listed the SD card found it held for more than 60 s and free within 104 s (xe2s-grain-tuned3-20261218:
# the tuned3 segment gave up at 60 s at 15:35:22; the next job opened at 15:36:06), with no other job running.
# Wait for it, and record each wait (UsbCamera.sessions) so the next sitting shows how long it was held.
SESSION_WAIT_SECONDS = 180


def now():
    """Wall-clock time for reports, to the millisecond, matching the camera queue's logs."""
    return datetime.now().astimezone().isoformat(timespec='milliseconds')


def open_when_free(open_session, wait=SESSION_WAIT_SECONDS, sleep=None, clock=None, record=None):
    """open_session(), retried while the camera reports its service session still open, at most `wait` s.
    record, when given, receives the attempts and seconds waited once the session opens or the wait ends."""
    from tools.fujicam.session import SESSION_ALREADY_OPEN
    sleep, clock = sleep or time.sleep, clock or time.monotonic
    started = clock()
    deadline, attempts = started + wait, 0
    while True:
        attempts += 1
        try:
            opened = open_session()
        except Exception as error:
            if SESSION_ALREADY_OPEN in str(error) and clock() < deadline:
                sleep(2)
                continue
            if record:
                record(dict(attempts=attempts, waited=round(clock() - started, 1), error=str(error)))
            raise
        if record:
            record(dict(attempts=attempts, waited=round(clock() - started, 1)))
        return opened


# A DRIVE choice change starts stock's preview of the new mode; OK sent 1.6 ms after RIGHT moved ADV. to
# MOTION PANORAMA was lost and DRIVE stayed open on that choice (memory-guard-modes-5, X-E2S, 2026-12-15;
# the emulator takes the same keys at once). OK waits this long after a choice change, and is sent once more
# only while DRIVE still shows the same mode and choice.
CHOICE_SETTLE_S = 1.0
# DRIVE keys are paced and a key the cursor did not follow is sent once more: verify-7 (X-E2S, 2026-12-15,
# straight after a USB restart with DRIVE on MOTION PANORAMA) sent UP 13 ms and 40 ms after the cursor
# moved, and the third UP was lost (row 6, 0x405d5828, for 3 s). modes-5 moved through the same rows at
# 6-10 ms, so the loss is a race with stock's mode preview, not the row order.
DRIVE_KEY_GAP_S = .3


def _drive_step(camera, key, predicate, what):
    """`step` for one DRIVE key, after the key gap; when the menu shows exactly what it showed before the
    key (pointer, cursor and active unchanged), the key was lost and is sent once more. Each key and the row
    it reached go to camera.drive_trace when the camera keeps one."""
    time.sleep(getattr(camera, 'key_gap', DRIVE_KEY_GAP_S))
    before = camera.menu()
    seen = (before['pointer'], before.get('cursor'), before['active'])
    try:
        menu = step(camera, key, predicate, what)
    except RouteError:
        now = camera.menu()
        if (now['pointer'], now.get('cursor'), now['active']) != seen:
            raise
        _trace(camera, key, now, lost=True)
        menu = step(camera, key, predicate, what + ', twice')
    _trace(camera, key, menu)
    return menu


def _trace(camera, key, menu, lost=False):
    trace = getattr(camera, 'drive_trace', None)
    if trace is not None:
        trace.append(dict(key=key, pointer=hex(menu['pointer'] or 0), cursor=menu.get('cursor'),
                          active=menu['active'], **(dict(lost=True) if lost else {})))


def wait(camera, predicate, what):
    """The menu once `predicate` holds; RouteError after the camera's timeout."""
    deadline = time.monotonic() + getattr(camera, 'timeout', 3.0)
    while True:
        menu = camera.menu()
        if predicate(menu):
            return menu
        if time.monotonic() >= deadline:
            selected = menu.get('selected_item')
            raise RouteError(f'{what}: pointer {menu["pointer"]:#x}, active {menu.get("active")}, '
                             f'selected {selected and selected["value"]}')
        time.sleep(.02)


def step(camera, key, predicate, what):
    """Press `key` and return as soon as the menu shows what it must cause.

    The predicate is the press's check, so no separate UI settle runs first: on
    the X-E2S the cursor had already moved when key off returned, and the
    settle added 0.3-1.1 s (probe-1, 2026-11-15)."""
    camera.press(key, settle=False)
    return wait(camera, predicate, what)


def _position(menu):
    selected = menu.get('selected_item')
    return menu['pointer'], selected and selected['index']


def until(camera, key, predicate, limit):
    """Repeat `key` while each press moves the cursor (or the list) and the menu stays open."""
    menu = camera.menu()
    for _ in range(limit):
        if predicate(menu):
            return menu
        before = _position(menu)
        menu = step(camera, key, lambda m, b=before: m.get('active', True) and _position(m) != b,
                    f'{key} moved nothing')
    if predicate(menu):
        return menu
    raise RouteError(f'{limit} {key} presses did not reach the target')


def shooting_menu(camera):
    """MENU once from REC, then the SHOOTING MENU list, as emulator/viewer/tab_rail.py.

    Stock marks the menu active before it builds its cursor, so the open menu is
    awaited until the cursor names the SHOOTING MENU or the tab rail."""
    if camera.menu()['active']:
        raise RouteError('SHOOTING MENU route needs REC with no menu')
    shooting, tabs = camera.nodes['shooting'], camera.nodes['tabs']
    menu = step(camera, 'menu', lambda m: m['active'] and m['pointer'] in (shooting, tabs),
                'MENU did not open the SHOOTING MENU')
    if menu['pointer'] == tabs:
        first = camera.navigation['shooting_first_tab']
        until(camera, 'up', lambda m: m['selected_item']['value'] == first, 6)
        step(camera, 'right', lambda m: m['pointer'] == shooting, 'RIGHT did not enter the SHOOTING MENU')


def select(camera, value):
    """Move the cursor to the row keyed `value` (tools/walkthroughs/navigation.py)."""
    from emulator.viewer.tab_rail import TabRailCamera
    from tools.walkthroughs.navigation import select_value
    menu = camera.menu()
    if menu['pointer'] == camera.nodes['shooting']:
        visible = [row['index'] for row, status in zip(menu['raw_items'], menu['item_statuses']) if status != 3]
        target, = (row['index'] for row in menu['raw_items'] if row['value'] == value)
        page = visible.index(target) // menu['rows_per_page']
        if visible.index(menu['cursor']) // menu['rows_per_page'] != page:
            rail = step(camera, 'left', lambda m: m['pointer'] == camera.nodes['tabs'], 'LEFT did not reach the tabs')
            tab = TabRailCamera._rail_tab(rail, camera.navigation['shooting_first_tab'] + page)
            until(camera, 'up' if tab < rail['selected_item']['value'] else 'down',
                  lambda m: m['selected_item']['value'] == tab, 6)
            step(camera, 'right', lambda m: m['pointer'] == camera.nodes['shooting'], 'RIGHT did not leave the tabs')
    select_value(camera, value)


def enter(camera):
    """RIGHT into the selected row's child list."""
    menu = camera.menu()
    child = menu['selected_item']['child_pointer']
    if not child:
        raise RouteError(f'Row {menu["selected_item"]["value"]} has no list to enter')
    step(camera, 'right', lambda m: m['active'] and m['pointer'] == child, 'RIGHT did not open the row')


def ok(camera):
    """MENU/OK on a choice: the choice list closes."""
    pointer = camera.menu()['pointer']
    step(camera, 'ok', lambda m: not m['active'] or m['pointer'] != pointer, 'OK did not apply the choice')


def choose(camera, value):
    """Move to the choice valued `value` by row position: stock lists are not
    sorted by value (CONTINUOUS lists 10 then 5)."""
    menu = camera.menu()
    rows = menu['raw_items']
    target, = (row['index'] for row in rows if row['value'] == value)
    down = (target - menu['selected_item']['index']) % len(rows)
    if menu.get('wraps_navigation'):
        key, presses = ('down', down) if down <= len(rows) - down else ('up', len(rows) - down)
    else:
        key = 'up' if target < menu['selected_item']['index'] else 'down'
        presses = abs(target - menu['selected_item']['index'])
    if hasattr(camera, 'left'):  # a long list (FOCUS BKT FRAMES) needs more than the route budget
        camera.left += presses
    until(camera, key, lambda m: m['selected_item']['value'] == value, len(rows))


def drive(camera, screen, mode, choice):
    """DRIVE = `mode` with its child choice valued `choice`, from REC, ending in REC.

    `screen` is the DRIVE screen's menu id. The DRIVE key must open it before
    any other press: kit 154 (2026-12-10) could not tell which list it had
    opened. FOCUS BKT shows a RAM copy of the stock node with a tenth mode
    (value 32 before ADV.); the copy keeps the menu id, and the modes are read
    from whichever list opened.

    Stock DRIVE node 0xaa12b4 is a column of nine modes that does not wrap. The reported
    pointer is the highlighted mode's child list, and UP/DOWN move the mode
    (camera run xe2s-observe drive-RUN1, 2026-11-15: DRIVE opened on STILL
    IMAGE 0xaae3e0, LEFT changed nothing, DOWN reached CONTINUOUS 0xa99988,
    each with cursor 0). Every press must reach the next mode's child. A
    choice other than the child's current one is entered with RIGHT, which
    must keep the mode and change the cursor record. MENU/OK must close the
    menu, and DRIVE is then reopened to check the mode and choice."""
    if camera.menu()['active']:
        raise RouteError('DRIVE route needs REC with no menu')
    # The cursor can still name the last menu when DRIVE marks itself active.
    menu = step(camera, 'drive', lambda m: m['active'] and m.get('menu_id') == screen and m.get('parent_pointer') and m['pointer'] in
                [row['child_pointer'] for row in camera.rows(m['parent_pointer'])], f'DRIVE did not open the DRIVE screen (menu {screen})')
    _trace(camera, 'drive', menu)
    modes = camera.rows(menu['parent_pointer'])
    children = [row['child_pointer'] for row in modes]
    target, = (row['index'] for row in modes if row['value'] == mode)
    # Straight to the mode, never across the ends: the X-E2S list does not wrap (kit 154, 2026-12-10: the fifth DOWN
    # from the last mode stayed on it).
    here = children.index(menu['pointer'])
    key = 'down' if target > here else 'up'
    for _ in range(abs(target - here)):
        here += 1 if key == 'down' else -1
        menu = _drive_step(camera, key, lambda m, c=children[here]: m['active'] and m['pointer'] == c,
                           f'{key.upper()} did not reach DRIVE mode row {here}')
    rows = menu['raw_items']
    choices = [dict(value=row['value'], index=row['index']) for row in rows]
    want, = (row['index'] for row in rows if row['value'] == choice)
    changed = menu['cursor'] != want
    if changed:
        before = _record(menu)
        menu = _drive_step(camera, 'right', lambda m: m['active'] and m['pointer'] == children[target]
                           and _record(m) != before, 'RIGHT did not enter the DRIVE choices')
        key = 'down' if want > menu['cursor'] else 'up'
        for _ in range(len(rows)):
            if menu['cursor'] == want:
                break
            cursor = menu['cursor']
            menu = _drive_step(camera, key, lambda m, c=cursor: m['active'] and m['pointer'] == children[target]
                               and m['cursor'] != c, f'{key.upper()} did not move the DRIVE choice')
        if menu['cursor'] != want:
            raise RouteError(f'DRIVE choice {choice} not reached')
    if changed:
        time.sleep(getattr(camera, 'choice_settle', CHOICE_SETTLE_S))
    else:
        time.sleep(getattr(camera, 'key_gap', DRIVE_KEY_GAP_S))
    try:
        step(camera, 'ok', lambda m: not m['active'], 'OK did not close DRIVE')
    except RouteError:
        menu = camera.menu()
        if not (menu['active'] and menu['pointer'] == children[target] and menu['cursor'] == want):
            raise
        step(camera, 'ok', lambda m: not m['active'], 'OK did not close DRIVE, twice')
    menu = step(camera, 'drive', lambda m: m['active'] and m['pointer'] in children, 'DRIVE did not reopen')
    if menu['pointer'] != children[target] or menu['cursor'] != want:
        raise RouteError(f'DRIVE reopened on {menu["pointer"]:#x} cursor {menu["cursor"]}, '
                         f'not {children[target]:#x} cursor {want}')
    step(camera, 'back', lambda m: not m['active'], 'BACK did not close DRIVE')
    return choices


def _record(menu):
    return tuple(menu.get(name) for name in ('cursor', 'subcursor', 'value_cursor'))


def close(camera):
    for _ in range(6):
        if not camera.menu()['active']:
            return
        before = _position(camera.menu())
        step(camera, 'back', lambda m, b=before: not m['active'] or _position(m) != b, 'BACK did nothing')
    raise RouteError('Menu did not close')


def run_route(camera, steps):
    if hasattr(camera, 'allow'):
        camera.allow(ROUTE_PRESSES)
    report = []
    for item in steps:
        op, *args = item
        if op == 'shooting_menu':
            shooting_menu(camera)
        elif op == 'select':
            select(camera, *args)
        elif op == 'enter':
            enter(camera)
        elif op == 'choose':
            choose(camera, *args)
        elif op == 'ok':
            ok(camera)
        elif op == 'close':
            close(camera)
        elif op == 'press':
            if camera.menu()['active']:
                raise RouteError(f'{args[0]} route needs REC with no menu')
            step(camera, *args, lambda m: m['active'], f'{args[0]} did not open a menu')
        elif op == 'drive':
            report.append(dict(drive_choices=drive(camera, *args)))
            continue
        else:
            raise ValueError('Unknown route step: ' + op)
        selected = camera.menu()['selected_item']
        report.append(dict(step=item, selected=selected and selected['value']))
    return report


# ----- the USB camera: tools.bringup.remote over a diagnostic session -----

class BlockReader:
    """Small reads served from whole `block`-byte reads; a miss reads one block at its address.

    Each USB read costs a round trip whatever its size up to the ff80 limit,
    and stock_menu reads a list one 8-byte row and one 4-byte status at a time."""

    def __init__(self, read, block):
        self.read, self.block, self.blocks = read, block, []

    def __call__(self, address, size):
        for start, data in self.blocks:
            if start <= address and address + size <= start + len(data):
                return data[address - start:address - start + size]
        data = bytes(self.read(address, max(size, self.block)))
        self.blocks.append((address, data))
        return data[:size]


class UsbCamera:
    """Synchronous menu reads and presses for the navigators above."""

    def __init__(self, firmware_id, keys):
        from emulator.viewer.camera_catalog import CameraCatalog
        catalog = CameraCatalog.load(firmware_id)
        self.keys, self.document = keys, dict(catalog.facts)
        addresses = self.document['facts']['walkthrough']['value']['addresses']
        self.nodes = dict(tabs=addresses['ui_tabs_menu_node'], shooting=addresses['ui_shooting_menu_node'],
                          setup=addresses['ui_setup_menu_node'])
        self.navigation, self.menu_layout = catalog.navigation, catalog.menu_layout
        self.cursor_layout, self.cursor = catalog.cursor_layout, addresses['menu_cursor']
        self.root_count = catalog.data['menus']['root_count']
        self.active_address = self.document['facts']['remote_menu']['value']['menu_active_address']
        self.log, self.left, self.on_press, self.sessions = [], ROUTE_PRESSES, None, []
        self.block = self.document['facts']['ff80_limits']['value']['memory_read']
        self.list_reads, self.reads = (None, None), 0
        self.loop = asyncio.new_event_loop()
        threading.Thread(target=self.loop.run_forever, daemon=True).start()

    def _run(self, coroutine):
        return asyncio.run_coroutine_threadsafe(coroutine, self.loop).result()

    def open(self):
        from fujimod import usb
        from tools.bringup.remote import Remote, SessionTransport
        from tools.fujicam.session import open_diagnostic
        self._session = open_diagnostic(usb.FirmwareLimits(**self.document['facts']['ff80_limits']['value']))
        connection = self._run(self._session.__aenter__())
        self.transport = SessionTransport.from_document(connection.session, self.document)
        self.remote = Remote(self.document, self.transport)
        self._run(self.remote.verify_identity())
        return self

    def close(self):
        self._end_session()
        self.loop.call_soon_threadsafe(self.loop.stop)

    def _end_session(self):
        self.transport.close()
        self._run(self._session.__aexit__(None, None, None))

    @contextlib.contextmanager
    def released(self):
        """The debug USB session closed while another process (fujimod-card)
        opens its own; the camera takes one session at a time. Each release is
        recorded in self.sessions: when ours closed, when the reopen began and
        how long the camera kept the session held."""
        entry = dict(release=now())
        self.sessions.append(entry)
        self._end_session()
        entry['closed'] = now()
        try:
            yield
        finally:
            entry['reopen'] = now()
            open_when_free(self.open, record=entry.update)
            entry['reopened'] = now()

    def read(self, address, size):
        self.reads += 1
        return self._run(self.remote.read(address, size))

    def state(self):
        return self._run(self.remote.state())

    def rows(self, pointer):
        from emulator.viewer.stock_menu import descriptor
        return descriptor(self.read, pointer, self.menu_layout, root_count=self.root_count)['raw_items']

    def menu(self):
        """The live cursor and its list in about two USB reads instead of one per row and status.

        The cursor block (pointer, cursor, statuses) is read fresh each call;
        the list's descriptor and rows are kept while the cursor stays on that
        list, and read again when it moves to another list or a route starts."""
        from emulator.viewer.stock_menu import current_menu
        layout = self.cursor_layout
        fresh = BlockReader(self.read, self.block)
        pointer = int.from_bytes(fresh(self.cursor, layout.size)[layout.fields['pointer']:][:4], 'little')
        if self.list_reads[0] != pointer:
            self.list_reads = (pointer, BlockReader(self.read, self.block))
        end = self.cursor + layout.status_offset + 1024 * layout.status_stride
        read = lambda address, size: (fresh if self.cursor <= address < end else self.list_reads[1])(address, size)
        menu = current_menu(read, self.cursor, layout, self.menu_layout, root_count=self.root_count)
        menu['active'] = int.from_bytes(self.read(self.active_address, 4), 'little')
        return menu

    def allow(self, presses):
        """The press budget for the next route; a press past it raises."""
        self.left, self.list_reads = presses, (None, None)

    def press(self, key, settle=True, **_):
        """Key on and off, then the settled UI state; without `settle` the caller checks the effect."""
        name = LOGICAL.get(key, key)
        if name not in self.keys:
            raise ValueError(f'{name} is not a mapped body key')
        if self.keys[name].service_guard or self.keys[name].position:
            raise RouteError(f'{self.keys[name].label} is not injected over USB')
        if self.left <= 0:
            raise RouteError('Press budget exhausted')
        self.left -= 1
        # reads: USB memory reads since the previous press.
        entry = dict(key=name, at=time.monotonic(), reads=self.reads)
        self.reads = 0
        self.log.append(entry)  # recorded before the press: a lost reply keeps it
        if self.on_press:
            self.on_press()
        if name == 'K_PLAY':
            # PLAY only between a settled REC and playback, asserting it arrived.
            modes = self.remote.ui_modes()
            entry['state'] = self._run(self.remote.playback(self.state()['ui_mode'] != modes['play']))
        elif settle:
            entry['state'] = self._run(self.remote.press(name))
        else:
            async def keys():
                await self.transport.key(name, True)
                await self.transport.key(name, False)
            self._run(keys())
        entry['settled'] = time.monotonic()
        return entry.get('state')

    def bug_report(self, words, **options):
        """Hold AUTO/DEL for the bug-report shortcut through Remote.bug_report,
        the one route that sends DELETE: from a settled REC with no menu,
        dialog, Focal session or report open, in a build that takes the hold
        itself (`words`: the build's report word addresses). Everywhere else
        DELETE stays refused, press('DELETE') included. Uses one press of the
        budget; returns the report words."""
        if 'DELETE' not in self.keys or self.keys['DELETE'].position:
            raise RouteError('This body has no AUTO/DEL key to hold')
        if self.left <= 0:
            raise RouteError('Press budget exhausted')
        self.left -= 1
        entry = dict(key='DELETE', route='bug_report', at=time.monotonic(), reads=self.reads)
        self.reads = 0
        self.log.append(entry)  # recorded before the press: a lost reply keeps it
        if self.on_press:
            self.on_press()
        entry['report'] = self._run(self.remote.bug_report(words, **options))
        entry['settled'] = time.monotonic()
        return entry['report']

    def until(self, key, predicate, limit, **_):
        until(self, key, predicate, limit)

    def screen(self, path):
        """A capture, or its error: a screenshot is evidence, not a reason to stop mid-run."""
        from tools.bringup.remote import RemoteError
        try:
            return self._run(self.remote.screen(path))
        except RemoteError as error:
            return dict(file=None, error=str(error))

    def to_rec(self):
        """BACK until REC with no menu and no pending mode change, at most six
        times. Where BACK changes nothing outside REC (playback, RAW
        CONVERSION: camera run capture-5, 2026-11-16, ui_mode 4) a half-press
        returns to REC. From playback with no menu open, PLAY returns to REC
        where the key is not guarded. Refuses when nothing changes the UI state."""
        modes = self.document['facts']['walkthrough']['value']['boot']['probe_plan']['ui_modes']
        self.allow(12)
        state = self.state()
        for _ in range(6):
            if state['ui_mode'] == modes['rec'] and not state['menu_active'] and not state['pending_mode']:
                return state
            before = state
            if (state['ui_mode'] == modes.get('play') and not state['menu_active'] and not state['pending_mode']
                    and 'K_PLAY' in self.keys and not self.keys['K_PLAY'].service_guard):
                state = self.press('K_PLAY')
                continue
            state = self.press('DISP_B')
            if state == before and state['ui_mode'] != modes['rec']:
                state = self.press('S1')
            if state == before:
                break
        raise RouteError(f'BACK did not return to REC: {state}')

    def probe(self):
        """Times USB reads and the parts of a press, for tools/camera_buttons speed work.

        In REC and again in the open menu: 4-byte and block reads, state(),
        menu() batched, on a fresh list and one read per row. Then three
        DOWN, each timed at key on, a 4-byte read, key off, UI settled and
        cursor moved, then three DOWN through step() (no settle), and BACK
        out. Eight checked presses; nothing is written."""
        from emulator.viewer.stock_menu import current_menu
        def timed(count, call):
            times = []
            for _ in range(count):
                start, reads = time.monotonic(), self.reads
                call()
                times.append((time.monotonic() - start, self.reads - reads))
            seconds = [t for t, _ in times]
            return dict(count=count, mean_s=sum(seconds) / count, max_s=max(seconds), reads=times[-1][1])
        def fresh_list():
            self.list_reads = (None, None)
            return self.menu()
        def reads(where):
            per_row = lambda: current_menu(self.read, self.cursor, self.cursor_layout, self.menu_layout,
                                           root_count=self.root_count)
            menu = self.menu()
            return dict(where=where, rows=len(menu['raw_items']),
                        word=timed(50, lambda: self.read(self.active_address, 4)),
                        block=timed(50, lambda: self.read(self.cursor, self.block)),
                        state=timed(20, self.state), menu=timed(50, self.menu),
                        menu_fresh_list=timed(20, fresh_list), menu_per_row=timed(20, per_row))
        report = dict(rec=reads('REC'))
        self.allow(8)
        step(self, 'menu', lambda m: m['active'], 'MENU did not open a menu')
        report['menu'] = reads('menu')
        for _ in range(3):
            if self.left <= 0:
                raise RouteError('Press budget exhausted')
            self.left -= 1
            before = _position(self.menu())
            entry = dict(key='DOWN', at=time.monotonic(), reads=self.reads)
            self.reads = 0
            self.log.append(entry)
            if self.on_press:
                self.on_press()
            async def keys():
                await self.transport.key('DOWN', True)
                entry['on'] = time.monotonic()
                await self.remote.read(self.active_address, 4)
                entry['read'] = time.monotonic()
                await self.transport.key('DOWN', False)
                entry['off'] = time.monotonic()
            self._run(keys())
            entry['state'] = self._run(self.remote.settle())
            entry['settled'] = time.monotonic()
            wait(self, lambda m: m['active'] and _position(m) != before, 'DOWN moved nothing')
            entry['moved'] = time.monotonic()
        for _ in range(3):
            before = _position(self.menu())
            step(self, 'down', lambda m, b=before: m['active'] and _position(m) != b, 'DOWN moved nothing')
            self.log[-1]['moved'] = time.monotonic()
        close(self)
        return report

    def hold(self, names, seconds, watch=(), interval=.02):
        """Hold keys in order (S1 then S2), release in reverse, then settle. watch: (address, size) ranges read every
        `interval` s while the keys are down, kept in self.watched as [host seconds, bytes of each range]."""
        if any(name not in self.keys for name in names) or not 0 < seconds <= 30:
            raise ValueError('Hold mapped keys for 0..30 seconds')
        self.watched = []
        async def hold():
            pressed = []
            try:
                for name in names:
                    await self.transport.key(name, True)
                    pressed.append(name)
                await self._watch(seconds, watch, interval)
            finally:
                for name in reversed(pressed):
                    await self.transport.key(name, False)
            return await self.remote.settle()
        state = self._run(hold())
        self.log.append(dict(hold=names, seconds=seconds, state=state, watched=len(self.watched)))
        return state

    def releases(self, count, period, watch=(), interval=.02, press=.1):
        """`count` single releases `period` s apart: S1 held throughout, S2 pressed `press` s each time, so the
        camera takes them as fast as it accepts them. watch as for hold."""
        if not 0 < count <= 20 or not press < period <= 5 or any(name not in self.keys for name in ('S1', 'S2')):
            raise ValueError('1..20 releases, each 0.1..5 s apart')
        self.watched = []
        async def releases():
            s1 = s2 = False
            try:
                await self.transport.key('S1', True)
                s1 = True
                for _ in range(count):
                    await self.transport.key('S2', True)
                    s2 = True
                    await self._watch(press, watch, interval)
                    await self.transport.key('S2', False)
                    s2 = False
                    await self._watch(period - press, watch, interval)
            finally:
                if s2:
                    await self.transport.key('S2', False)
                if s1:
                    await self.transport.key('S1', False)
            return await self.remote.settle()
        state = self._run(releases())
        self.log.append(dict(releases=count, period=period, state=state, watched=len(self.watched)))
        return state

    async def _watch(self, seconds, watch, interval):
        """Wait `seconds`, reading the watched ranges every `interval` s meanwhile."""
        end = time.monotonic() + seconds
        while True:
            if watch:
                at = time.monotonic()
                self.watched.append([at, *[bytes(await self.remote.read(address, size)) for address, size in watch]])
            left = end - time.monotonic()
            if left <= 0:
                return
            await asyncio.sleep(min(interval, left) if watch else left)


# ----- sittings: shots, movies and bursts counted on the mounted SD card -----

MEDIA = ('.JPG', '.RAF', '.MOV')


def sd_files():
    """Media files on the queue's FujiMod mount, or None without a mount."""
    import os
    root = os.environ.get('FUJIMOD_CAMERA_MOUNT')
    if not root:
        return None
    return {str(p) for p in Path(root, 'sd/DCIM').rglob('*') if p.suffix.upper() in MEDIA}


def new_files(files, before, *, timeout, quiet, sleep, clock):
    """Wait until new media stops arriving for `quiet` seconds; returns them sorted."""
    if before is None:
        # Without the mount nothing shows when saving ends; the MENU after a 5 s
        # movie was ignored while the X-E2S still saved it (2026-11-15 bright-movies).
        sleep(quiet * 3)
        return None
    deadline = clock() + timeout
    last, seen = clock(), set()
    while clock() < deadline:
        now = files() - before
        if now != seen:
            seen, last = now, clock()
        elif seen and clock() - last >= quiet:
            break
        sleep(.5)
    return sorted(seen)


def run_segment(camera, routes, steps, files=sd_files, sleep=time.sleep, clock=time.monotonic):
    report = []
    wait = lambda before, timeout, quiet: new_files(files, before, timeout=timeout, quiet=quiet,
                                                    sleep=sleep, clock=clock)
    for step in steps:
        op, *args = step
        before = files()
        if op == 'route':
            report.append(dict(step=step, route=run_route(camera, routes[args[0]]['steps'])))
            continue
        if op == 'shots':
            for _ in range(args[0]):
                before = files()
                camera.hold(['S1', 'S2'], .3)
                report.append(dict(step=step, files=wait(before, 20, 2)))
            continue
        if hasattr(camera, 'allow'):
            camera.allow(2)
        if op == 'movie':
            camera.press('FUNCTION')
            sleep(args[0])
            camera.press('FUNCTION')
            report.append(dict(step=step, files=wait(before, 30, 3)))
        elif op == 'burst':
            camera.hold(['S1', 'S2'], args[0])
            found = wait(before, 120, 5)
            report.append(dict(step=step, files=found, frames=None if found is None else
                               len({Path(f).stem for f in found})))
        else:
            raise ValueError('Unknown sitting step: ' + op)
    return report


def load_sitting(path, routes):
    plan = json.loads(Path(path).read_text())
    names = set()
    for segment in plan['segments']:
        if 'checkpoint' in segment:
            continue
        if segment['name'] in names:
            raise ValueError('Duplicate segment: ' + segment['name'])
        names.add(segment['name'])
        for op, *args in segment['steps']:
            if op == 'route' and args[0] not in routes:
                raise ValueError(f'{segment["name"]}: unknown route {args[0]}')
            if op not in ('route', 'shots', 'movie', 'burst'):
                raise ValueError(f'{segment["name"]}: unknown step {op}')
    return plan


# ----- the verification job -----

def verify_plan(keys):
    """Each mapped momentary key once, from REC with the menu closed, ending there.

    Position switches (power, focus selector, dials) are not injected: an event
    that disagrees with the physical position desynchronizes the body. Keys
    marked service_guard are never injected. PLAY goes through
    Remote.playback, from REC and back; AUTO/DEL (DELETE) only through
    UsbCamera.bug_report, which needs a bug-report build.
    """
    plan = [('S1', 'REC'), ('AE-LOCK', 'REC'), ('AF-LOCK', 'REC'),
            ('EXE_M', 'menu opens'), ('DOWN', 'menu'), ('UP', 'menu'), ('LEFT', 'tab rail'), ('RIGHT', 'menu'),
            ('CMD_RIGHT', 'menu'), ('CMD_LEFT', 'menu'), ('DISP_B', 'menu closes'),
            ('K_Q', 'Q opens'), ('DISP_B', 'Q closes'), ('ISO', 'DRIVE opens'), ('DISP_B', 'DRIVE closes'),
            ('CMD_PUSH', 'REC'), ('CMD_PUSH', 'REC'),
            ('S2', 'one photo'), ('FUNCTION', 'movie starts'), ('FUNCTION', 'movie stops')]
    if 'K_PLAY' in keys and not keys['K_PLAY'].service_guard:
        plan += [('K_PLAY', 'playback opens'), ('K_PLAY', 'REC')]
    pressed = {name for name, _ in plan}
    skipped = sorted(name for name, key in keys.items() if name not in pressed)
    if any(not (keys[name].position or keys[name].service_guard) for name in skipped):
        raise ValueError(f'Verification plan misses momentary keys: {skipped}')
    return plan, skipped


def physical_name(control, name, safety):
    """The name printed on the body for a key, or for the dial or switch whose position it is."""
    source = control if control in safety.get('positions', {}) else name
    if source not in safety.get('physical', {}):
        raise ValueError(f'{control}: {name} has no physical name')
    return safety['physical'][source]


def resolve(keys, name):
    """The firmware key for a name a person typed: the physical name or the firmware key, case-insensitive."""
    by_name = {}
    for key in keys.values():
        by_name[key.name.lower()] = by_name[key.physical.lower()] = key.name
    return by_name.get(name.lower(), name)


def describe(key):
    return dict(button=key.label, key=key.name, control=key.control, on=hex(key.event), off=hex(key.off),
                record=None if key.record is None else hex(key.record), effect=key.effect,
                side_effects=key.side_effects, service_guard=key.service_guard)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=('table', 'press', 'set', 'verify', 'sitting', 'segment', 'probe'))
    parser.add_argument('names', nargs='*')
    parser.add_argument('--firmware', required=True)
    parser.add_argument('--out', type=Path)
    parser.add_argument('--execute', action='store_true', help='Talk to the camera (camera queue jobs only)')
    args = parser.parse_args(argv)
    keys, routes = load(args.firmware)
    if args.command == 'table':
        print(json.dumps([describe(key) for key in keys.values()], indent=1))
        return
    if args.command == 'sitting':
        # One queue job per segment; a checkpoint is a stop for the owner.
        plan = load_sitting(args.names[0], routes)
        for segment in plan['segments']:
            if 'checkpoint' in segment:
                print('# CHECKPOINT: ' + segment['checkpoint'])
                continue
            print(f'.venv/bin/python tools/camera_queue.py submit --camera {plan["camera"]} --no-thread --needs-mount '
                  f'--name {plan["name"]}-{segment["name"]} -- .venv/bin/python tools/camera_buttons.py segment '
                  f'{args.names[0]} {segment["name"]} --firmware {args.firmware} '
                  f'--out out/sittings/{plan["name"]}/{segment["name"]} --execute')
        return
    if args.command == 'segment':
        plan = load_sitting(args.names[0], routes)
        segment, = (s for s in plan['segments'] if s.get('name') == args.names[1])
        print(json.dumps(segment))
    elif args.command == 'press':
        args.names = [resolve(keys, name) for name in args.names]
        unknown = [name for name in args.names if name not in keys]
        if unknown or not args.names:
            raise SystemExit(f'Unmapped keys: {unknown}' if unknown else 'Name keys to press')
        work = [(name, '') for name in args.names]
    elif args.command == 'set':
        if len(args.names) != 1 or args.names[0] not in routes:
            raise SystemExit('Routes: ' + ', '.join(routes))
        route = routes[args.names[0]]
        print(json.dumps(dict(route=args.names[0], writes=route['writes'], steps=route['steps'])))
    else:
        work, skipped = verify_plan(keys)
        print(json.dumps(dict(skipped=skipped)))
    if args.command in ('press', 'verify') and not args.execute:
        for name, expect in work:
            print(json.dumps(dict(describe(keys[name]), expect=expect)))
    if not args.execute:
        return
    out = args.out or ROOT / 'out/camera-buttons' / args.firmware
    if (out / 'report.json').exists():
        # A queue retry would replay presses from wherever the first attempt
        # stopped: refuse before USB, so the retry fails and the job parks.
        raise SystemExit(f'{out} holds an earlier attempt; inspect it and choose a new --out')
    out.mkdir(parents=True, exist_ok=True)
    camera = open_when_free(UsbCamera(args.firmware, keys).open)
    report = dict(firmware=args.firmware, command=args.command, names=args.names, steps=[])
    def save():
        report['presses'] = camera.log
        (out / 'report.json').write_text(json.dumps(report, indent=1, default=str))
    camera.on_press = save
    save()
    try:
        report['known_state'] = camera.to_rec()
        camera.allow(len(work) if args.command in ('press', 'verify') else ROUTE_PRESSES)
        if args.command == 'probe':
            report['probe'] = camera.probe()
        elif args.command == 'set':
            report['steps'] = run_route(camera, routes[args.names[0]]['steps'])
            report['end'] = dict(state=camera.state(), screen=camera.screen(out / 'end.png'))
        elif args.command == 'segment':
            report['start'] = dict(state=camera.state(), screen=camera.screen(out / 'start.png'))
            report['steps'] = run_segment(camera, routes, segment['steps'])
            report['end'] = dict(state=camera.state(), screen=camera.screen(out / 'end.png'))
        else:
            report['steps'].append(dict(baseline=camera.state(), screen=camera.screen(out / '00-baseline.png')))
            movie_before = None
            for number, (name, expect) in enumerate(work, 1):
                before = sd_files()
                state = camera.press(name)
                shot = camera.screen(out / f'{number:02d}-{name}.png')
                entry = dict(button=keys[name].label, key=name, expect=expect, state=state, screen=shot)
                if args.command == 'press':
                    menu = camera.menu()
                    entry['menu'] = dict(
                        active=menu['active'], pointer=hex(menu['pointer']),
                        parent=hex(menu.get('parent_pointer') or 0), cursor=menu['cursor'],
                        subcursor=menu.get('subcursor'), value_cursor=menu.get('value_cursor'),
                        rows=[(row['value'], hex(row['child_pointer']), status) for row, status in
                              zip(menu['raw_items'], menu['item_statuses'])])
                # The SD card is the proof of a photo or a movie, not the OSD.
                if name == 'S2':
                    entry['files'] = new_files(sd_files, before, timeout=20, quiet=2, sleep=time.sleep, clock=time.monotonic)
                elif name == 'FUNCTION' and movie_before is None:
                    movie_before = before
                elif name == 'FUNCTION':
                    entry['files'] = new_files(sd_files, movie_before, timeout=30, quiet=3, sleep=time.sleep, clock=time.monotonic)
                report['steps'].append(entry)
    except BaseException as error:
        report['error'] = repr(error)
        raise
    finally:
        # Every run ends with BACK to REC, whatever stopped it.
        try:
            report['final_state'] = camera.to_rec()
        except Exception as error:
            report['final_state'] = dict(error=repr(error))
        save()
        camera.close()
    print(out / 'report.json')


if __name__ == '__main__':
    main()
