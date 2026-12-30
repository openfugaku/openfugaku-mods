"""Facts-driven menu control over a production ff80 session.

The controller owns no board, firmware maps, USB discovery or camera defaults.
Transports supply a session and a clock; addresses and key names come from facts.
"""
from contextlib import asynccontextmanager
import asyncio
import hashlib
import json
import math
from pathlib import Path
import time


class RemoteError(RuntimeError):
    pass


class BugReportRefused(RemoteError):
    """Remote.bug_report refused before sending DELETE: nothing was pressed."""


# Firmware whose camera sessions refuse UI mode 12 (service/JIG) before any command.
JIG_REFUSED = {'x70-110': 'X70', 'xt20-211': 'X-T20'}


# The bug-report mod's words a USB hold reads (decomp/mods/bug-report/report.h, x70.c).
BUG_REPORT_WORDS = ('report_enabled', 'report_visible', 'report_phase', 'report_serial', 'report_error',
                    'report_usb_holds')
FOCAL_SESSION_WORD = 'Focalized_sessionPhase'
FOCAL_SESSION_CLOSED = 0  # decomp/mods/focalized-ui/handover.h FOCALIZED_SESSION_CLOSED
REPORT_IDLE, REPORT_REQUESTED, REPORT_CAPTURE, REPORT_WRITE, REPORT_DONE, REPORT_FAILED = range(6)
REPORT_HOLD_SECONDS = 1.5  # report.h REPORT_HOLD_MS


def bug_report_refusal(state, report, modes):
    """Why a DELETE hold must not be sent now, or None. Only REC accepts it:
    in playback DELETE opens stock's ERASE, and a menu, dialog or Focal
    session would take the key or hide what the report should show."""
    if state['ui_mode'] != modes['rec']:
        return f'UI mode {state["ui_mode"]} is not REC ({modes["rec"]})'
    if state['menu_active']:
        return 'a stock menu or dialog is open'
    if state['pending_mode']:
        return f'a mode change to {state["pending_mode"]} is pending'
    if report.get(FOCAL_SESSION_WORD, FOCAL_SESSION_CLOSED) != FOCAL_SESSION_CLOSED:
        return f'a Focal UI session is open (phase {report[FOCAL_SESSION_WORD]})'
    if report['report_enabled'] != 1:
        return 'BUG REPORT SHORTCUT is OFF'
    if report['report_visible']:
        return 'the report screen is shown'
    if report['report_phase'] not in (REPORT_IDLE, REPORT_DONE, REPORT_FAILED):
        return f'a report is running (phase {report["report_phase"]})'
    return None


class SessionTransport:
    def __init__(self, session, *, sleep=asyncio.sleep, monotonic=time.monotonic,
                 remote_facts=None, read_bytes=256, write_bytes=1, event_bytes=256, firmware_id=None,
                 uncached_alias=0, read_gate=None):
        self.session, self.sleep, self.monotonic = session, sleep, monotonic
        self.remote_facts, self.firmware_id, self.uncached_alias = remote_facts, firmware_id, uncached_alias
        self._bulk = None
        self.read_gate = read_gate
        self._pattern = False
        self.read_bytes, self.write_bytes = read_bytes, write_bytes
        self.event_bytes = event_bytes
        self._remote_camera = None
        self._remote_camera_poll = None

    def _camera_for_poll(self, poll_seconds):
        if self.remote_facts is None:
            return None
        if self._remote_camera is not None and self._remote_camera_poll == poll_seconds:
            return self._remote_camera
        self.close()
        from fujimod.remote import Camera

        self._remote_camera = Camera.from_ff80(
            self.session,
            self.remote_facts,
            read_bytes=self.read_bytes,
            write_bytes=self.write_bytes,
            event_bytes=self.event_bytes,
            poll_seconds=poll_seconds,
        )
        self._remote_camera_poll = poll_seconds
        return self._remote_camera

    def close(self):
        if self._remote_camera is not None:
            self._remote_camera.close()
            self._remote_camera = None
            self._remote_camera_poll = None

    @classmethod
    def from_document(cls, session, document):
        """Enable Rust range waits when the selected catalog has remote facts."""
        from fujimod.emulator.catalog import resolve_firmware
        from fujimod.remote import facts_from_selection

        limits = document['facts']['ff80_limits']['value']
        try:
            selected = resolve_firmware(document['firmware_id'])
        except ValueError as error:
            if not str(error).startswith('unknown firmware identity '):
                raise
            remote_facts = None
        else:
            try:
                remote_facts = facts_from_selection(selected)
            except RuntimeError as error:
                if 'selected firmware has no remote facts' not in str(error):
                    raise
                remote_facts = None
        return cls(session, remote_facts=remote_facts,
                   read_bytes=limits['memory_read'], write_bytes=limits['memory_write'],
                   event_bytes=limits.get('console', 256), firmware_id=document['firmware_id'],
                   uncached_alias=document['facts']['remote_menu']['value']['uncached_alias'],
                   read_gate=document['facts'].get('debug_gate', {}).get('value'))

    async def read(self, address, size):
        from fujimod.usb import memory
        return (await memory.read_range(self.session, address, size))

    async def read_bulk(self, address, size):
        """A large read through the stock tag 0x80 / E1 bulk window (about 12 MiB/s
        instead of one 256-byte ff80 round trip per block), or None when the
        firmware has no qualified bulk window. The window is qualified once per
        session with read-only checks."""
        if self._bulk is None and self.firmware_id is None:
            self._bulk = False
        if self._bulk is None:
            # Pattern-source catalogs (X-T3): the stock pattern scratch is the E1 source,
            # opened only when the volatile read gate is already set.
            from tools.fujicam.pattern_window import PatternWindowError, catalog_source, PatternWindow
            document = catalog_source(self.firmware_id)
            if document is not None:
                try:
                    self._bulk = await PatternWindow.open(self.session, document, self.read_gate) or False
                    self._pattern = self._bulk is not False
                except PatternWindowError as error:
                    raise RemoteError(f'Bulk window unavailable: {error}') from error
        if self._bulk is None:
            from tools.fujicam.bulk import prepare_bulk
            from tools.fujicam.bulk_facts import load
            from tools.fujicam.camera import Camera, limits_for_profile
            try:
                profile = load(self.firmware_id)
            except ValueError as error:
                if not str(error).startswith('Unresolved stock bulk path'):
                    raise RemoteError(f'Bulk window unavailable: {error}') from error
                self._bulk = False
            else:
                camera = Camera(self.session, limits_for_profile(profile))
                self._bulk = await prepare_bulk(camera, profile, {}, lambda: None)
        # The window spans DRAM through its uncached alias, as Remote.read does: a
        # physical plane address (grain sitting 0x6aa47c0) is outside it otherwise.
        if self._pattern:
            return await self._bulk.read(address - self.uncached_alias if address >= self.uncached_alias else address, size)
        return None if self._bulk is False else (await self._bulk.read(address | self.uncached_alias, size))

    async def key(self, name, pressed):
        from fujimod import usb
        return (await self.session.send_key(name, usb.KeyState.On if pressed else usb.KeyState.Off))

    async def wait_memory(self, ranges, predicate, *, timeout, poll_interval, condition):
        camera = self._camera_for_poll(poll_interval)
        if camera is None:
            return None
        deadline = camera.now + round(timeout * 1_000_000_000)
        return await camera.wait_until_memory(
            predicate, ranges, deadline=deadline, condition=condition
        )

    async def wait_stable_memory(self, ranges, *, stable_spans, equals, stable_comparisons,
                                 timeout, poll_interval, condition):
        # Leave slack for the async timer/waker round trip so the check cadence
        # stays within the caller's requested interval.
        camera = self._camera_for_poll(poll_interval * .95)
        if camera is None:
            return None
        deadline = camera.now + round(timeout * 1_000_000_000)
        return await camera.wait_until_stable_memory(
            ranges,
            stable_spans=stable_spans,
            equals=equals,
            stable_comparisons=stable_comparisons,
            deadline=deadline,
            condition=condition,
        )


class Remote:
    def __init__(self, document, transport, *, gate_words=()):
        if document.get('format_version') != 2:
            raise ValueError('Unsupported firmware facts format')
        self.document, self.transport = document, transport
        self.facts = document['facts']
        self.names = {row['name'].upper(): row['name'] for row in self.value('debug_keys')}
        self.controls = self.value('remote_menu')
        self.gate_words = list(gate_words)
        self.history = []
        self._verified = False

    @classmethod
    def load(cls, path, transport):
        return cls(json.loads(Path(path).read_text()), transport)

    def value(self, name):
        item = self.facts.get(name)
        if item is None or item['value'] is None:
            raise ValueError(f'Firmware facts do not resolve {name}')
        return item['value']

    async def read(self, address, size):
        alias = self.controls['uncached_alias']
        data = (await self.transport.read(address | alias, size))
        if len(data) != size:
            raise RemoteError(f'Truncated memory read at {address:#x}: {len(data)}/{size}')
        return data

    async def word(self, address):
        return int.from_bytes((await self.read(address, 4)), 'little')

    async def verify_identity(self):
        checks = [dict(row) for row in self.value('identity_checks')]
        if not checks:
            raise ValueError('Firmware facts contain no identity checks')
        if self.gate_words:
            from tools.bringup.locators.firmware_image import FirmwareImage
            from tools.runtime_install.xp5 import apply_gate_words
            apply_gate_words(FirmwareImage(self.document['firmware_id']), checks, self.gate_words, required=False)
        for check in checks:
            data = (await self.read(check['address'], check['size']))
            if hashlib.sha256(data).hexdigest() != check['sha256']:
                raise RemoteError(f'Firmware identity mismatch at {check["address"]:#x}')
        self._verified = True

    def state_layout(self):
        fields = dict(ui_mode=self.value('ui_mode'), cursor=self.value('menu_cursor'),
                      menu_node=self.controls['menu_node_address'],
                      menu_active=self.controls['menu_active_address'],
                      pending_mode=self.controls['pending_mode_address'])
        # Read adjacent RAM fields in the same ff80 transaction. Besides
        # avoiding redundant exchanges, this reduces opportunities for mode/
        # pending or node/cursor to change between separate USB requests.
        groups = []
        for address in sorted(set(fields.values())):
            if groups and address - groups[-1][-1] <= 16 and address - groups[-1][0] < 64:
                groups[-1].append(address)
            else:
                groups.append([address])
        return fields, groups

    def sizes(self):
        """Decode the UI mode and active flag at their native widths."""
        mode = self.controls.get('mode_size', 4)
        return dict(ui_mode=mode, pending_mode=mode,
                    menu_active=self.controls.get('menu_active_size', 4))

    @staticmethod
    def decode_state(fields, blocks, sizes=None):
        def word(name, address):
            size = (sizes or {}).get(name, 4)
            start, data = next((start, data) for start, data in blocks
                               if start <= address and address + 4 <= start + len(data))
            return int.from_bytes(data[address-start:address-start+size], 'little')
        return {name: word(name, address) for name, address in fields.items()}

    def observe(self, read):
        """Synchronous passive observation for emulator predicate waits."""
        fields, groups = self.state_layout()
        return self.decode_state(fields, [(group[0], bytes(read(group[0], group[-1]-group[0]+4)))
                                          for group in groups], self.sizes())

    async def state(self, *, read=None):
        """Observe facts addresses; an optional reader is passive debugger I/O."""
        read = self.read if read is None else read
        fields, groups = self.state_layout()
        blocks = []
        for group in groups:
            start = group[0]
            data = (await read(start, group[-1] - start + 4))
            blocks.append((start, data))
        return self.decode_state(fields, blocks, self.sizes())

    async def settle(self, *, timeout=15.0, expected=None, poll_interval=.1, state_read=None):
        wait_state = getattr(self.transport, 'wait_state', None)
        if wait_state is not None:
            return await wait_state(self, expected=expected, timeout=timeout)
        wait_stable_memory = getattr(self.transport, 'wait_stable_memory', None)
        if (wait_stable_memory is not None and expected is None and state_read is None
                and math.isfinite(timeout)
                and 0 < timeout and math.isfinite(poll_interval) and .1 <= poll_interval <= 60):
            fields, groups = self.state_layout()
            ranges = [(group[0], group[-1] - group[0] + 4) for group in groups]
            try:
                reads = await wait_stable_memory(
                    ranges,
                    stable_spans=[(address, 4) for address in sorted(set(fields.values()))],
                    equals=[(fields['pending_mode'], bytes(self.sizes()['pending_mode']))],
                    stable_comparisons=2,
                    timeout=timeout,
                    poll_interval=poll_interval,
                    condition='stable UI state',
                )
            except RuntimeError as error:
                if str(error).startswith('Timed out waiting for '):
                    raise RemoteError(str(error)) from error
                raise
            if reads is not None:
                return self.decode_state(fields, reads, self.sizes())
        wait_memory = getattr(self.transport, 'wait_memory', None)
        if (wait_memory is not None and state_read is None and math.isfinite(timeout)
                and 0 < timeout and math.isfinite(poll_interval) and 0 < poll_interval <= 60):
            fields, groups = self.state_layout()
            ranges = [(group[0], group[-1] - group[0] + 4) for group in groups]
            previous = None
            stable = 0
            last_state = None
            predicate_error = []

            def settled(reads):
                nonlocal previous, stable, last_state
                state = self.decode_state(fields, reads, self.sizes())
                last_state = state
                matches = (state == previous and state['pending_mode'] == 0)
                if matches and expected is not None:
                    try:
                        matches = bool(expected(state))
                    except BaseException as error:
                        predicate_error.append(error)
                        return True
                stable = stable + 1 if matches else 0
                previous = state
                return stable >= 2

            try:
                reads = await wait_memory(
                    ranges, settled, timeout=timeout, poll_interval=poll_interval,
                    condition='stable UI state',
                )
            except RuntimeError as error:
                if predicate_error:
                    raise predicate_error[0]
                if str(error).startswith('Timed out waiting for '):
                    raise RemoteError(str(error)) from error
                raise
            if predicate_error:
                raise predicate_error[0]
            if reads is not None:
                if last_state is None:
                    last_state = self.decode_state(fields, reads, self.sizes())
                return last_state
        deadline = self.transport.monotonic() + timeout
        previous = None
        stable = 0
        while self.transport.monotonic() < deadline:
            state = (await self.state()) if state_read is None else (await self.state(read=state_read))
            stable = stable + 1 if (state == previous and state['pending_mode'] == 0
                                    and (expected is None or expected(state))) else 0
            if stable >= 2:
                return state
            previous = state
            await self.transport.sleep(poll_interval)
        raise RemoteError('UI did not reach a stable state before the deadline')

    async def press(self, key, *, hold=None, expected=None, poll_interval=.1, state_read=None, timeout=15.0):
        token = key.upper()
        if token not in self.names:
            raise ValueError(f'Firmware does not accept key {key!r}')
        name = self.names[token]
        if hold is not None and not 0 < hold <= .5:
            raise ValueError('Key hold must be greater than zero and at most .5 seconds')
        if not self._verified:
            (await self.verify_identity())
        # A failed/unknown exchange propagates without retry or recovery I/O.
        (await self.transport.key(name, True))
        if hold is not None and not getattr(self.transport, 'scanned_contacts', False):
            await self.transport.sleep(hold)
        (await self.transport.key(name, False))
        state = (await self.settle(timeout=timeout, expected=expected, poll_interval=poll_interval,
                                   state_read=state_read))
        self.history.append(dict(key=name, state=state))
        return state

    def ui_modes(self):
        """The firmware's REC and playback UI modes (facts walkthrough boot probe plan)."""
        walkthrough = self.facts.get('walkthrough') or {}
        modes = ((walkthrough.get('value') or {}).get('boot', {}).get('probe_plan', {}).get('ui_modes'))
        if not modes or 'rec' not in modes or 'play' not in modes:
            raise ValueError('Firmware facts do not resolve the REC and playback UI modes')
        return modes

    async def playback(self, enter, *, timeout=15.0, accept=5.0, presses=3):
        """PLAY between REC and playback, the ordinary stock transition a hand press makes.

        PLAY is sent only from a settled REC (enter) or playback (leave) state
        with no menu open and no mode change pending; anything else, a service
        (JIG) or setup mode included, refuses before the key. Stock drops a key
        that arrives while it is still drawing the previous mode, so a press is
        repeated (up to `presses` in all) only when, `accept` seconds later,
        the UI is still settled in the starting mode with nothing pending. A
        press that started a transition must reach the other mode within
        `timeout` seconds, or this raises."""
        modes = self.ui_modes()
        start, target = (modes['rec'], modes['play']) if enter else (modes['play'], modes['rec'])
        where, goal = ('REC', 'playback') if enter else ('playback', 'REC')
        state = (await self.settle())
        if state['ui_mode'] != start or state['menu_active'] or state['pending_mode']:
            raise RemoteError(f'PLAY is sent only from {where} with no menu open: {state}')
        for _ in range(presses):
            try:
                state = (await self.press('K_PLAY', expected=lambda value: value['ui_mode'] != start, timeout=accept))
            except RemoteError:
                state = (await self.state())
                if state['ui_mode'] == start and not state['pending_mode'] and not state['menu_active']:
                    continue  # dropped: nothing changed
                try:
                    state = (await self.settle(expected=lambda value: value['ui_mode'] != start, timeout=timeout))
                except RemoteError as error:
                    raise RemoteError(f'PLAY did not reach {goal}: {error}') from error
            if state['ui_mode'] != target:
                raise RemoteError(f'PLAY did not reach {goal}: {state}')
            return state
        raise RemoteError(f'PLAY did not reach {goal}: {presses} presses left the UI in {where}')

    async def bug_report(self, words, *, hold=2.0, taken=1.0, timeout=30.0, poll_interval=.1):
        """Hold DELETE (AUTO/DEL) over USB for the bug-report shortcut, from REC only.

        `words` maps BUG_REPORT_WORDS, and FOCAL_SESSION_WORD in a build with
        Focal UI, to their addresses in the installed build (its mods.elf).
        Before the key: a settled REC with no stock menu or dialog
        (menu_active), no mode change pending, no Focal session, the shortcut
        on and no report running or shown. Playback, where DELETE deletes, and
        every other mode are refused (BugReportRefused, nothing pressed).
        The build must take the press itself
        (report_usb_holds counts it within `taken` seconds); otherwise DELETE
        is released at once and this raises, since stock had it. DELETE is
        held `hold` seconds in all and released (the build requests the
        report at a release after 1.5 s); the report must start and reach
        REPORT_DONE or REPORT_FAILED within `timeout` seconds. Returns the report words and the times."""
        missing = [name for name in BUG_REPORT_WORDS if name not in words]
        if missing:
            raise BugReportRefused(f'This build takes no USB bug-report hold: no {", ".join(missing)}')
        if 'DELETE' not in self.names:
            raise ValueError('Firmware does not accept key DELETE')
        if hold < REPORT_HOLD_SECONDS + .2:
            raise ValueError(f'A hold of {hold} s is shorter than the shortcut\'s {REPORT_HOLD_SECONDS} s')
        modes = self.ui_modes()
        try:
            state = await self.settle()
        except RemoteError as error:
            raise BugReportRefused(f'DELETE is held only from a settled REC: {error}') from error
        report = await self.bug_report_words(words)
        refusal = bug_report_refusal(state, report, modes)
        if refusal:
            raise BugReportRefused(f'DELETE is held only from REC with no menu, dialog or report open: {refusal}')
        name = self.names['DELETE']
        start = self.transport.monotonic()
        await self.transport.key(name, True)
        try:
            while True:
                now = await self.bug_report_words(words)
                if now['report_usb_holds'] != report['report_usb_holds']:
                    break
                if self.transport.monotonic() - start >= taken:
                    raise RemoteError(f'The build did not take DELETE within {taken} s; stock had it: {now}')
                await self.transport.sleep(poll_interval)
            took = self.transport.monotonic() - start
            await self.transport.sleep(max(0.0, hold - took))
        finally:
            await self.transport.key(name, False)
        released = self.transport.monotonic()
        started = None
        while self.transport.monotonic() - released < timeout:
            now = await self.bug_report_words(words)
            if started is None and (now['report_phase'] != report['report_phase']
                                    or now['report_serial'] != report['report_serial']):
                started = self.transport.monotonic() - released
            if started is not None and now['report_phase'] in (REPORT_DONE, REPORT_FAILED):
                result = dict(now, held_seconds=round(released - start, 3), taken_seconds=round(took, 3),
                              started_seconds=round(started, 3),
                              finished_seconds=round(self.transport.monotonic() - released, 3))
                self.history.append(dict(key=name, route='bug_report', report=result))
                return result
            await self.transport.sleep(poll_interval)
        if started is None:
            raise RemoteError(f'The bug report did not start after the DELETE hold: {now}')
        raise RemoteError(f'The bug report did not finish within {timeout} s: {now}')

    async def bug_report_words(self, words):
        names = BUG_REPORT_WORDS + ((FOCAL_SESSION_WORD,) if FOCAL_SESSION_WORD in words else ())
        return {name: (await self.word(words[name])) for name in names}

    async def goto(self, row, *, max_presses=64):
        if type(row) is not int or not 0 <= row < 4096:
            raise ValueError('Row must be a zero-based nonnegative cursor index below 4096')
        if type(max_presses) is not int or not 0 <= max_presses <= 4096:
            raise ValueError('Navigation budget must be 0..4096 presses')
        state = (await self.settle())
        if not state['menu_active']:
            raise RemoteError('Open the menu before selecting a row')
        node = state['menu_node']
        visited = set()
        for _ in range(max_presses + 1):
            if state['menu_node'] != node or not state['menu_active']:
                raise RemoteError('Navigation left the current menu')
            if state['cursor'] == row:
                return state
            if state['cursor'] in visited:
                raise RemoteError(f'Row {row} is unavailable; navigation repeated cursor {state["cursor"]}')
            visited.add(state['cursor'])
            if len(visited) > max_presses:
                break
            direction = 'down' if state['cursor'] < row else 'up'
            previous = state['cursor']
            state = (await self.press(self.controls['keys'][direction],
                expected=lambda value: value['cursor'] != previous or value['menu_node'] != node
                                       or not value['menu_active']))
        raise RemoteError(f'Row {row} was not reached within {max_presses} presses')

    async def screen(self, output, *, read_pixels=None):
        """Capture what the display scans out; an optional reader is passive
        emulator debugger I/O, and a session transport with a bulk window reads
        the pixels in one bulk transfer per buffer.

        Where the facts name the display engine's window registers (EXR II),
        the capture is the graphics group's enabled windows as the engine
        composes them, read from the registers: Focalized UI shows its own
        windows there while stock's front-buffer pointer keeps naming the
        shooting screen it last drew (X-E2S 0.3.0 candidate 3c0cc90923a).
        Elsewhere it is the buffer the stock front-buffer pointer names.

        The front (pointer or windows) is read again afterwards; a copy it moved
        under is retried up to three times. Where live view keeps flipping the
        double buffer behind a still menu (RB18, X-E2S menu glyph kit: 0x2b47000
        and 0x2847000), a front read twice with the same bytes held still for
        the whole of both copies, so that copy is a whole frame and is kept
        (`stable_content`).
        """
        from .screen import capture_framebuffer, compose_windows
        layout = self.value('framebuffer')
        if not self._verified:
            (await self.verify_identity())
        Path(output).parent.mkdir(parents=True, exist_ok=True)
        pointer_checks, reader, read_seconds = [], 'passive', 0.0
        copies, stable_content = {}, False
        for attempt in range(3):
            # Double-buffered UIs flip while they redraw (X-E2S camera run
            # 1794692289966047000-xe2s-usb-buttons-verify-1.log): start the
            # copy only once the front has held for 0.1 s.
            front = (await self._front(layout))
            for _ in range(20):
                await self.transport.sleep(.1)
                held = (await self._front(layout))
                if held == front:
                    break
                front = held
            began = time.monotonic()
            planes = []
            for address, count in self._front_buffers(layout, front):
                raw, reader = (await self._copy(address, count, read_pixels))
                planes.append(raw)
            read_seconds = round(time.monotonic() - began, 3)
            after = (await self._front(layout))
            pointer_checks.append(dict(before=self._front_sources(front), after=self._front_sources(after)))
            raw = b''.join(planes)
            if front == after:
                break
            if copies.get(front) == raw:
                stable_content = True
                break
            copies[front] = raw
            if attempt < 2:
                await self.transport.sleep(.1)
        else:
            raise RemoteError(f'Framebuffer changed during all 3 capture attempts: {pointer_checks}')
        result = {}
        if 'window_registers' in layout:
            raw, layout = compose_windows(front, planes, layout)
            result['windows'] = [window._asdict() for window in front]
        frame = capture_framebuffer(raw, layout)
        digest = frame.save(Path(output))
        return dict(file=str(output), address=front if isinstance(front, int) else front[-1].source, width=layout['width'], height=layout['height'],
                    sha256=digest, pointer_checks=pointer_checks, stable_content=stable_content,
                    reader=reader, read_seconds=read_seconds, **result)

    async def _front(self, layout):
        """The shown buffer: the stock pointer's target, or the enabled windows."""
        from .screen import scanout_windows, window_registers
        if 'window_registers' not in layout:
            return (await self.word(layout['pointer_address'])) & layout['address_mask']
        block, size, alphas = window_registers(layout)
        windows = scanout_windows((await self.read(block, size)), (await self.word(alphas)), layout)
        if not windows:
            raise RemoteError(f'Display engine {layout["instance"]} shows no window of group {layout["layer"]}')
        return windows

    @staticmethod
    def _front_buffers(layout, front):
        from .screen import window_bytes
        if isinstance(front, int):
            return [(front, (layout['height'] - 1) * layout['stride_bytes'] + layout['width'] * 4)]
        return [(window.source, window_bytes(window)) for window in front]

    @staticmethod
    def _front_sources(front):
        """The pointer's buffer, or the windows' buffers topmost last."""
        return front if isinstance(front, int) else [window.source for window in front]

    async def _copy(self, address, count, read_pixels):
        # One bulk transfer through the stock window where the body has one (about 0.1-1 s on the X-E2S),
        # else 256-byte FF80 reads; a retry is cheap only on the bulk path.
        if read_pixels is not None:
            raw = (await read_pixels(address, count))
            if raw is not None:
                return raw, 'passive'
        if hasattr(self.transport, 'read_bulk'):
            raw = (await self.transport.read_bulk(address | self.controls['uncached_alias'], count))
            if raw is not None:
                return raw, 'bulk'
        return (await self.read(address, count)), 'ff80'


async def dispatch(remote, fields):
    if len(fields) == 1 and fields[0] == 'state':
        return (await remote.state())
    if len(fields) == 2 and fields[0] == 'press':
        return (await remote.press(fields[1]))
    if len(fields) == 2 and fields[0] == 'goto':
        return (await remote.goto(int(fields[1], 0)))
    if len(fields) == 2 and fields[0] == 'screen':
        return (await remote.screen(fields[1]))
    if len(fields) in (2, 3) and fields[0] == 'words':
        address, count = int(fields[1], 0), int(fields[2], 0) if len(fields) == 3 else 1
        return dict(address=hex(address), words=[hex(await remote.word(address + 4 * i)) for i in range(count)])
    raise ValueError('Commands: press KEY, screen FILE.png, words ADDRESS [COUNT], state, goto ROW, quit')


def screen_main(argv):
    """`python -m tools.bringup screen FIRMWARE --png OUT`: one rear-screen capture from a camera."""
    import argparse
    from tools import firmware_registry as registry
    parser = argparse.ArgumentParser(prog='python -m tools.bringup screen',
                                     description='Capture the rear screen through the camera session.')
    parser.add_argument('firmware')
    parser.add_argument('--png', type=Path, required=True)
    args = parser.parse_args(argv)
    facts = registry.load(args.firmware)['_dir'] / 'facts.json'
    asyncio.run(main(['--facts', str(facts), '--transport', 'camera', 'screen', str(args.png)]))


async def main(argv=None):
    import argparse
    from contextlib import contextmanager
    import shlex
    import sys
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--facts', type=Path, required=True)
    parser.add_argument('--transport', choices=('emulator', 'camera'), default='emulator')
    parser.add_argument('--gate', action='store_true', help='pin session_gate_words from sibling runtime-install.json')
    parser.add_argument('command', nargs='*', help='Omit for commands on stdin in one session')
    args = parser.parse_args(argv)
    document = json.loads(args.facts.read_text())
    gate_words = []
    if args.gate:
        runtime = args.facts.parent / 'runtime-install.json'
        gate_words = json.loads(runtime.read_text()).get('session_gate_words', []) if runtime.exists() else []
        if not gate_words:
            raise ValueError('Gate mode requires session_gate_words in runtime-install.json')
    if args.transport == 'emulator':
        from .emulator_target import connect
    else:
        @asynccontextmanager
        async def connect(document):
            from fujimod import usb
            from tools.fujicam.session import open_diagnostic
            limits = usb.FirmwareLimits(**document['facts']['ff80_limits']['value'])
            async with open_diagnostic(limits) as connection:
                transport = SessionTransport.from_document(connection.session, document)
                try:
                    yield transport
                finally:
                    transport.close()
    async with connect(document) as transport:
        remote = Remote(document, transport, gate_words=gate_words) if gate_words else Remote(document, transport)
        (await remote.verify_identity())
        camera = args.transport == 'camera'
        if camera:
            from . import progress
            progress.record_camera(document['firmware_id'], 'camera-identity', source='tools.bringup.remote')
        # Session policy: this entry point controls normal REC and must not
        # enter a JIG session or add an exit-guard write. Both bodies use JIG=12.
        body = JIG_REFUSED.get(document['firmware_id'])
        if args.transport == 'camera' and body and (await remote.state())['ui_mode'] == 12:
            raise RemoteError(f'Normal REC control refuses an {body} service/JIG session')
        async def run(fields):
            result = await dispatch(remote, fields)
            if camera and fields[0] == 'goto':
                progress.record_camera(document['firmware_id'], 'camera-menu', source='tools.bringup.remote')
            print(json.dumps(result), flush=True)
        if args.command:
            await run(args.command)
        else:
            for line in sys.stdin:
                fields = shlex.split(line)
                if not fields:
                    continue
                if fields == ['quit']:
                    break
                await run(fields)


if __name__ == '__main__':
    asyncio.run(main())
