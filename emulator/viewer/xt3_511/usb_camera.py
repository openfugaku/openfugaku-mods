"""X-T3 5.11 walkthrough adapter for the physical camera over USB.

The same surface as `XT3Camera` (walkthrough.py) that the X-T3 guides and `focal_nav` use, backed
by an ff80 diagnostic session instead of the strict board. Inputs are the stock debug-key events
(`facts.json` `debug_keys`); state is read from RAM; screenshots are the OSD framebuffer the
firmware presents (`facts.json` `framebuffer`). Nothing is written to camera memory: the `board`
shim refuses writes, and the only commands sent are memory reads, the stock pattern-window setup
for bulk reads, and key events from `KEYS`.

The session runs on a private asyncio loop thread; every method here is synchronous. The
installed build is the walkthrough runner's `--map` build directory: its `mods.map` supplies mod
symbols and its region files (`manifest.json` `regions`) are compared with the running regions
when the adapter opens; a mismatch raises ValueError before any guide runs.
"""
from contextlib import asynccontextmanager
from pathlib import Path
import asyncio
import concurrent.futures
import hashlib
import json
import struct
import threading
import time

from emulator.viewer.xt3_511.card import map_symbols
from emulator.viewer.xt3_511.position_controls import PositionControls
from tools import stock_facts
from tools.walkthroughs.menu_crawl import UsbRequestTimeout

# Walkthrough controls -> stock debug-key names. The walkthrough catalog's `inputs.bindings` are ADC
# ladder names (DISP_BACK, Q); the USB debug keys name the same buttons DISP_B and K_Q.
KEYS = {'up': 'UP', 'down': 'DOWN', 'left': 'LEFT', 'right': 'RIGHT', 'menu_ok': 'EXE_M',
        'back': 'DISP_B', 'quick': 'K_Q'}
# Rear command dial, one key event per firmware step: CMD_LEFT steps +1 and CMD_RIGHT -1 in the Focal
# Q screen (camera walk of the Q menu). The front dial's C_DIAL+/- did nothing in Q, so it is not driven.
DIALS = {'rear_command_dial': ('CMD_LEFT', 'CMD_RIGHT')}
# Walkthrough buttons this adapter does not send, and why. Fn1 is a GPIO pad (0.14), not an ADC ladder
# button; no Fn1 debug key has been tested over USB, so it is not driven.
UNDRIVEN = {'fn1': 'Fn1 is not driven over USB on the X-T3: it is the GPIO pad 0.14, which no tested debug key presses',
            'fn2': 'Fn2 has no debug key tested over USB on the X-T3',
            'focus_press': 'The focus lever press has no debug key tested over USB on the X-T3',
            'front_dial_press': 'The front dial press has no debug key tested over USB on the X-T3',
            'rear_dial_press': 'The rear dial press has no debug key tested over USB on the X-T3',
            'ae_lock': 'AE-L has no debug key tested over USB on the X-T3',
            'af_lock': 'AF-L has no debug key tested over USB on the X-T3'}
SHUTTER = ('S1', 'S2')
# Every key this adapter may send. DRIVE (and every other key) is never sent.
SENDABLE = frozenset(KEYS.values()) | {key for pair in DIALS.values() for key in pair} | frozenset(SHUTTER)

# shoot() stays refused until a shutter probe has passed on the camera: S1 then S2 over the debug-key path
# takes one still (`xpp_still_mains` +1; `xpp_still_begins` +3, the main plane and two secondary planes),
# drive is single frame, USB still answers and the camera returns to REC.
SHUTTER_PROBE = dict(date='2026-11-26', result='xpp_still_mains +1, xpp_still_begins +3, burst 0, REC')

SLOW_BYTES = 256      # ff80 memory read limit per request
BULK_BYTES = 1024     # reads of at least this size go through the stock pattern window
REGION_CHECK_BYTES = 4096
DATA_CHECK_BYTES = 1024
INSTRUCTIONS_PER_SECOND = 1e9  # the emulator's presentation clock; converts guide instruction limits


class CameraWriteRefused(PermissionError):
    pass


class UsbBoard:
    """The `board` guides and the Focal readers pass around: reads go over USB, writes refuse."""

    def __init__(self, camera):
        self._camera = camera
        self._origin = time.monotonic_ns()

    @property
    def instructions(self):
        """The session's clock in the emulator's presentation unit (INSTRUCTIONS_PER_SECOND): the camera counts
        no instructions, so the order of recorded commits and checks is the host's monotonic time."""
        return (time.monotonic_ns() - self._origin) * int(INSTRUCTIONS_PER_SECOND) // 1_000_000_000

    def read_memory(self, address, size):
        return self._camera.read(address, size)

    def write_memory(self, address, data):
        raise CameraWriteRefused(f'The physical camera adapter never writes memory ({address:#x}, {len(data)} bytes)')


class BuildInventory:
    """The installed build directory when no SD card inventory is given (manifest, map symbols)."""

    def __init__(self, build):
        self.build = Path(build)
        self.manifest = json.loads((self.build / 'manifest.json').read_text())
        self.symbols = map_symbols((self.build / 'mods.map').read_text(errors='replace'))

    def identity(self):
        return dict(build=str(self.build),
                    mods_map_sha256=hashlib.sha256((self.build / 'mods.map').read_bytes()).hexdigest())


def load_facts(firmware_id):
    from tools import firmware_registry
    entry = firmware_registry.load(firmware_id)
    return json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())


@asynccontextmanager
async def usb_transport(facts):
    """The ff80 diagnostic session as a `SessionTransport` (read, read_bulk, key)."""
    from fujimod import usb
    from tools.bringup.remote import SessionTransport
    from tools.fujicam.session import open_diagnostic
    limits = usb.FirmwareLimits(**facts['facts']['ff80_limits']['value'])
    async with open_diagnostic(limits, max_reply_bytes=1024 * 1024, timeout_ms=15000) as connection:
        transport = SessionTransport.from_document(connection.session, facts)
        try:
            yield transport
        finally:
            transport.close()


class _LoopThread:
    """A private event loop on a daemon thread that holds the async session open."""

    def __init__(self, connect, timeout):
        self.timeout = timeout
        self.loop = asyncio.new_event_loop()
        self.thread = threading.Thread(target=self.loop.run_forever, name='xt3-usb-camera', daemon=True)
        self.thread.start()
        self._stop = None
        ready = concurrent.futures.Future()

        async def hold():
            self._stop = asyncio.Event()
            try:
                async with connect() as transport:
                    ready.set_result(transport)
                    await self._stop.wait()
            except BaseException as error:
                if not ready.done():
                    ready.set_exception(error)
                raise
        self._holder = asyncio.run_coroutine_threadsafe(hold(), self.loop)
        try:
            self.transport = ready.result(timeout)
        except BaseException:
            self._shutdown()
            raise

    def run(self, coroutine, timeout=None):
        limit = self.timeout if timeout is None else timeout
        if not 0 < limit < float('inf'):
            coroutine.close()
            raise ValueError(f'A USB request needs a finite positive time limit, not {limit!r}')
        future = asyncio.run_coroutine_threadsafe(coroutine, self.loop)
        try:
            return future.result(limit)
        except concurrent.futures.TimeoutError:
            # A request the camera never answers must not stay queued on the session behind later requests.
            future.cancel()
            raise UsbRequestTimeout(f'The camera did not answer a USB request within {limit:g} s') from None

    def close(self):
        if self._stop is not None and not self._holder.done():
            self.loop.call_soon_threadsafe(self._stop.set)
            try:
                self._holder.result(self.timeout)
            finally:
                self._shutdown()
        else:
            self._shutdown()

    def _shutdown(self):
        if self.loop.is_running():
            self.loop.call_soon_threadsafe(self.loop.stop)
        self.thread.join(self.timeout)


class XT3UsbCamera(PositionControls):
    """A physical X-T3 over USB with the XT3Camera walkthrough surface."""

    BODY = 'X-T3'
    LIMITS = ('Physical camera over USB: inputs are stock debug-key events, state is read from RAM, '
              'screenshots are the presented OSD framebuffer (no live view behind it). A screen is complete '
              'when Focal has presented every requested frame, or stock UI mode and menu flag held, for '
              'two polls. Wall-clock timing.')
    HOLD = 0.15          # seconds a key is held
    POLL = 0.03          # seconds between state polls
    WAIT = 4.0           # default seconds for a press's effect
    SETTLE_POLLS = 2
    SETTLE_TIMEOUT = 5.0
    SHUTTER_HALF = 0.4   # seconds S1 is held before S2
    STILL_TIMEOUT = 10.0
    CALL_TIMEOUT = 30.0  # seconds for one USB request
    RECOVERY_PRESSES = 12  # BACK presses return_to_shooting makes before it gives up
    TOUCH = 'Touch input is not driven over USB on the X-T3'

    gpio = None
    dials = None
    menu_coverage = None

    def __init__(self, inventory, output, *, catalog, connect=None, facts=None):
        """`inventory.build` is the build directory installed on the camera. `connect()` is an async
        context manager yielding the session transport (default: the ff80 diagnostic session)."""
        self.catalog, self.inventory, self.output = catalog, inventory, Path(output)
        self.build = Path(inventory.build)
        self.manifest = json.loads((self.build / 'manifest.json').read_text())
        if self.manifest.get('target') != catalog.firmware_id:
            raise ValueError(f'Build targets {self.manifest.get("target")}, not {catalog.firmware_id}')
        self.symbols = map_symbols((self.build / 'mods.map').read_text(errors='replace'))
        data = catalog.data
        self._observation = data['observation']
        self._bindings = data['inputs']['bindings']
        self._unsupported = data['inputs']['unsupported']
        self.facts = load_facts(catalog.firmware_id) if facts is None else facts
        self._framebuffer = self.facts['facts']['framebuffer']['value']
        target = Path(catalog.root) / 'decomp/mods/targets' / f'{catalog.firmware_id}.json'
        self.target = json.loads(target.read_text()) if target.is_file() else None
        self.board = UsbBoard(self)
        self.guide, self._closed, self._start = None, True, time.monotonic()
        self._frame, self._captures = None, 0
        self._session = None
        self._session = _LoopThread(connect or (lambda: usb_transport(self.facts)), self.CALL_TIMEOUT)
        try:
            self.region_checks = self._verify_build()
        except BaseException:
            self.close()
            raise
        from .focalized_ui_display import Xt3FocalizedUIDisplay
        from .focalized_ui_menu import Xt3FocalizedUIMenu
        self.focalized_ui_display = Xt3FocalizedUIDisplay.from_symbols(self.symbols)
        self.focalized_ui_menu = (None if self.focalized_ui_display is None else
                                  Xt3FocalizedUIMenu(self.symbols, self.focalized_ui_display,
                                                     self.build / 'mods.elf'))
        self.fixtures = [dict(
            description='Physical X-T3 running the installed FujiMod build, driven over USB',
            build=self._identity(), region_checks=self.region_checks,
            limits='The camera starts in whatever state the owner left it; the build identity is the '
                   'compared region bytes, not a hash of all running memory')]

    def _identity(self):
        identity = getattr(self.inventory, 'identity', None)
        if identity is not None:
            return identity()
        return dict(build=str(self.build))

    def _verify_build(self):
        """Compare the start and end of the code region and the start of the data region's read-only part
        with the build's region files. ValueError on any mismatch."""
        checks = []
        for region in self.manifest['regions']:
            if 'file' not in region:
                continue
            content = (self.build / region['file']).read_bytes()
            base = int(region['address'], 16)
            if region['file'] == 'region.bin':
                spans = [(0, REGION_CHECK_BYTES), (max(0, len(content) - REGION_CHECK_BYTES), REGION_CHECK_BYTES)]
            else:
                spans = [(0, DATA_CHECK_BYTES)]
            for offset, count in spans:
                count = min(count, len(content) - offset)
                live = self.read(base + offset, count)
                expected = content[offset:offset + count]
                mismatched = sum(a != b for a, b in zip(live, expected))
                checks.append(dict(file=region['file'], address=hex(base + offset), size=count, mismatched=mismatched))
                if mismatched:
                    raise ValueError(f'The camera is not running this build: {region["file"]} differs at '
                                     f'{base + offset:#x} ({mismatched} of {count} bytes)')
        if not checks:
            raise ValueError('The build manifest lists no region files to verify')
        return checks

    def close(self):
        session, self._session = self._session, None
        if session is not None:
            session.close()

    # USB primitives

    def _run(self, coroutine):
        if self._session is None:
            coroutine.close()
            raise RuntimeError('The USB session is closed')
        return self._session.run(coroutine)

    def read(self, address, size):
        """Bytes at `address`: the pattern window for `BULK_BYTES` or more, else 256-byte ff80 reads."""
        transport = self._session.transport if self._session is not None else None
        if transport is None:
            raise RuntimeError('The USB session is closed')
        if size >= BULK_BYTES:
            data = self._run(transport.read_bulk(address, size))
            if data is None:
                raise RuntimeError(f'No bulk window for a {size}-byte read at {address:#x}')
        else:
            data = b''.join(bytes(self._run(transport.read(address + offset, min(SLOW_BYTES, size - offset))))
                            for offset in range(0, size, SLOW_BYTES))
        data = bytes(data)
        if len(data) != size:
            raise RuntimeError(f'Short read at {address:#x}: {len(data)} of {size} bytes')
        return data

    async def _tap(self, keys, hold):
        """Press `keys` in order, hold, release in reverse order; releases even when a press fails."""
        transport = self._session.transport
        pressed = []
        try:
            for key in keys:
                if key not in SENDABLE:
                    raise PermissionError(f'Key {key} is not sendable')
                pressed.append(key)
                await transport.key(key, True)
                await asyncio.sleep(hold)
        finally:
            for key in reversed(pressed):
                await transport.key(key, False)

    def _seconds(self):
        return time.monotonic() - self._start

    def _record(self, name, pressed):
        if self.guide is not None and not self._closed:
            return self.guide.input(name, pressed, self._seconds())
        return None

    # Waiting

    def _timeout(self, instruction_limit, seconds):
        if seconds is not None:
            return seconds
        if instruction_limit is not None:
            return max(self.WAIT, instruction_limit / INSTRUCTIONS_PER_SECOND)
        return self.WAIT

    def wait_until(self, predicate, description, *, instruction_limit=None, seconds=None):
        end = time.monotonic() + self._timeout(instruction_limit, seconds)
        while True:
            value = predicate()
            if value:
                return value
            if time.monotonic() >= end:
                raise TimeoutError(f'{self.BODY} camera timed out waiting for {description}: {self.state()}')
            time.sleep(self.POLL)

    def _display_key(self):
        """What a settled screen holds still: Focal's requested/presented counters while it owns the display,
        else stock's UI mode word and menu flag."""
        display = self.focalized_ui_display
        if display is not None and display.owns_display(self.board):
            status = display.status(self.board)
            return ('focal', status.requested, status.presented)
        return ('stock', self.ui_word(), self.menu_open())

    @staticmethod
    def _settled(key):
        return key[0] != 'focal' or key[1] == key[2]

    def _settle(self, timeout=None):
        history = []
        end = time.monotonic() + (self.SETTLE_TIMEOUT if timeout is None else timeout)
        while True:
            key = self._display_key()
            history = (history + [key])[-self.SETTLE_POLLS:]
            if (len(history) == self.SETTLE_POLLS and all(k == history[0] for k in history)
                    and self._settled(key)):
                return key
            if time.monotonic() >= end:
                raise TimeoutError(f'{self.BODY} camera screen did not settle: {history}')
            time.sleep(self.POLL)

    def settle(self, quiet=None):
        self._settle()

    def wait_stock_still(self, quiet=4_000_000_000, limit=60_000_000_000):
        """Wait until stock's UI word, menu flag and cursor row have held for `quiet` (emulator instructions
        at the presentation clock, so 4e9 is 4 s)."""
        hold = quiet / INSTRUCTIONS_PER_SECOND
        last = [self.stock_state() + (self.cursor_row(),), time.monotonic()]

        def still():
            now = self.stock_state() + (self.cursor_row(),)
            if now != last[0]:
                last[:] = [now, time.monotonic()]
            return time.monotonic() - last[1] >= hold
        self.wait_until(still, 'the stock hand-off to finish', seconds=limit / INSTRUCTIONS_PER_SECOND)

    # Observation (RAM reads only)

    def card_file(self, path):
        raise NotImplementedError('The physical camera adapter does not read SD card files')

    def u32(self, address):
        return struct.unpack('<I', self.read(address, 4))[0]

    def word(self, address):
        """The word at an address or a linked mod symbol, as the shared walkthroughs read it."""
        if isinstance(address, str):
            address = self.mod_address(address)
        return self.u32(address)

    def mode(self):
        return self.read(self._observation['ui_mode'], 1)[0]

    def ui_word(self):
        return self.u32(self._observation['ui_mode'])

    def menu_open(self):
        return self.u32(self._observation['menu_open'])

    def cursor_row(self):
        return self.u32(self._observation['menu_cursor_row'])

    def stock_state(self):
        return (self.ui_word(), self.menu_open())

    def frame_sequence(self):
        return self._captures if self._frame is not None else None

    def state(self):
        return dict(seconds=round(self._seconds(), 3), ui_word=hex(self.ui_word()), menu_open=self.menu_open(),
                    cursor_row=self.cursor_row(), frame=self.frame_sequence())

    def stock_address(self, name):
        if self.target is None:
            raise KeyError(f'{self.catalog.firmware_id} has no mod target document for {name}')
        return int(self.target['symbols'][name], 16)

    def mod_address(self, name):
        if name not in self.symbols:
            raise KeyError(f'{name} is not linked into this build')
        return self.symbols[name]

    def mod_value(self, name, width=4):
        return int.from_bytes(self.read(self.mod_address(name), width), 'little')

    def menu_table(self, header):
        layout = {field['name']: field['offset'] for field in self.target['menu_layout']['table_header']['fields']}
        end = int(self.target['menu_layout']['row_end'], 16)
        stride = self.target['menu_layout']['key_list']['stride']
        rows, resources = self.u32(header + layout['rows']), self.u32(header + layout['resources'])
        table = []
        for index in range(64):
            key, child = struct.unpack('<II', self.read(rows + stride * index, 8))
            if key == end:
                return table
            table.append(dict(key=key, child=child,
                              words=list(struct.unpack('<12I', self.read(resources + 0x30 * index, 0x30)))))
        raise ValueError(f'Menu table {header:#x} has no end row')

    def unsupported(self, control):
        """Why a control cannot be driven, or None: the catalog's reasons, touch, which the USB debug keys
        do not carry, and the buttons in `UNDRIVEN`."""
        if control == 'touch':
            return self.TOUCH
        return UNDRIVEN.get(control) or self._unsupported.get(control)

    def execution_provenance(self):
        return dict(execution_mode='camera', substitutions=[], continuations=[],
                    physical=dict(transport='usb', build_verified=True, build=self._identity(),
                                  region_checks=self.region_checks),
                    started_from=dict(kind='cold', execution_mode='camera', ancestry=[]))

    # Focalized UI

    def published_snapshot(self):
        menu = self.focalized_ui_menu
        return None if menu is None else menu.snapshot(self.board)

    def page_kind(self):
        menu = self.focalized_ui_menu
        return None if menu is None else menu.page_kind(self.board)

    def disabled_choices(self):
        menu = self.focalized_ui_menu
        return None if menu is None else menu.disabled_choices(self.board)

    def injected_keys(self):
        return self.mod_value('xpp_menu_injected_keys')

    def quick_state(self):
        return self.focalized_ui_menu.quick_state(self.board)

    def focal_health(self):
        return self.focalized_ui_display.health(self.board)

    def focal_status(self):
        return self.focalized_ui_display.status(self.board)

    # Position dials and switches

    def control_position(self, control):
        """The catalog position of a dial or switch, from the key stock's key bitmap shows set now; None when
        no keyed position is set."""
        return self._held_position(control)

    def set_position(self, control, position, *, until=None, description=None, instruction_limit=None):
        """Physical dials and switches are turned by hand: this accepts only the position the control already
        holds, and refuses any other (no debug key moves the control)."""
        if position not in self._position_keys(self._catalog_selection(), control):
            raise ValueError(f'{position!r} is not a position of {control}')
        held = self.control_position(control)
        if held != position:
            raise NotImplementedError(f'{control} is at {held}: the {self.BODY} dial or switch is not driven over USB, '
                                      f'turn it to {position} by hand')
        self._settle()

    def record_mode(self):
        """Stock's INPUT eRecordMode byte (walkthrough.json observation.record_mode)."""
        return self.read(self._observation['record_mode']['address'], 1)[0]

    # Recording

    def start_recording(self, guide):
        from .focal_coverage import FocalMenuCoverage
        self.guide, self._closed = guide, False
        self._start = time.monotonic()
        if self.menu_coverage is None:
            self.menu_coverage = FocalMenuCoverage.for_camera(self, self.build, self.target)
        guide.report['fixtures'].extend(self.fixtures)
        guide.report['profile'] = dict(configuration_id=self.catalog.profile.boot_inputs['configuration_id'],
                                       build=self._identity())
        guide.report['limits'] = self.LIMITS

    def begin_segment(self):
        self._start = time.monotonic()

    def stop_recording(self):
        self._closed = True

    def verify_option(self, item, option, verify):
        """The illustrated postconditions of the latest native commit of `item` (focal_coverage)."""
        if self.menu_coverage is None:
            raise ValueError('Option verification requires a build with a catalog menu manifest')
        self.menu_coverage.verify_option(item, option, verify)

    def rebind(self, output):
        raise NotImplementedError('A physical camera session cannot be forked')

    @staticmethod
    def frame_rgb(raw, width, height):
        """RGB bytes of the OSD framebuffer's 32-bit pixels (R in byte 3, G 2, B 1; camera walk screenshots)."""
        rgb = bytearray(width * height * 3)
        rgb[0::3], rgb[1::3], rgb[2::3] = raw[3::4], raw[2::4], raw[1::4]
        return bytes(rgb)

    def _read_frame(self):
        fb = self._framebuffer
        width, height, stride = fb['width'], fb['height'], fb['stride_bytes']
        if stride != width * 4:
            raise ValueError('Only an unpadded 32-bit framebuffer is supported')
        address = self.u32(fb['pointer_address']) & fb['address_mask']
        if not address:
            raise RuntimeError('The OSD framebuffer pointer is null')
        return width, height, self.frame_rgb(self.read(address, stride * height), width, height)

    def capture(self):
        """The presented 720x480 OSD frame once the screen has settled."""
        from fujimod.recording import Frame
        settled = self._settle()
        width, height, rgb = self._read_frame()
        self._frame, self._captures = (width, height, rgb), self._captures + 1
        image = Frame.rgb(width, height, rgb)
        if self.guide is not None and not self._closed:
            self.guide.frame(image, self._seconds())
            self.guide.report.setdefault('captures', []).append(dict(
                sequence=self._captures, width=width, height=height, seconds=round(self._seconds(), 3),
                settled=list(settled), state=self.state()))
        return image

    def pixels(self, box):
        width, _, rgb = self._frame
        left, top, right, bottom = box
        return [tuple(rgb[3 * (y * width + x):3 * (y * width + x) + 3])
                for y in range(top, bottom) for x in range(left, right)]

    # Physical input

    def press(self, control, until=None, *, description=None, instruction_limit=None):
        """Hold one button `HOLD` seconds, release it, wait for `until` (None: any change of UI word, menu
        flag or cursor row; False: no wait) and for the screen to settle. Returns the guide's press index."""
        key = KEYS.get(control)
        if key is None:
            raise NotImplementedError(self.unsupported(control) or f'No {self.BODY} USB key for {control}')
        before = (self.ui_word(), self.menu_open(), self.cursor_row())
        coverage = self.menu_coverage if self.guide is not None and not self._closed else None
        place = coverage.observe() if coverage is not None else None
        name = self._bindings.get(control, key)
        index = self._record(name, True)
        try:
            self._run(self._tap([key], self.HOLD))
        finally:
            self._record(name, False)
        if until is None:
            until = lambda: (self.ui_word(), self.menu_open(), self.cursor_row()) != before
        if until is not False:
            self.wait_until(until, description or f'the effect of {control}', instruction_limit=instruction_limit)
        self._settle()
        if coverage is not None:
            coverage.record(place, index)
        return index

    def turn_dial(self, control, steps, *, until=None, description=None, instruction_limit=None):
        """Turn the rear command dial `steps` firmware steps (positive: CMD_LEFT, the Q screen's +1)."""
        if control not in DIALS:
            raise NotImplementedError(f'{control} is not driven over USB on the {self.BODY}')
        if type(steps) is not int or steps == 0:
            raise ValueError('A dial turn requires a nonzero step count')
        key = DIALS[control][0 if steps > 0 else 1]
        name = f'{control}.increase' if steps > 0 else f'{control}.decrease'
        self._record(name, True)
        try:
            for _ in range(abs(steps)):
                self._run(self._tap([key], self.HOLD))
        finally:
            self._record(name, False)
        if until is not None:
            self.wait_until(until, description or f'the effect of {control}', instruction_limit=instruction_limit)
        self._settle()
        return abs(steps)

    def touch_screen(self, phase, x, y):
        raise NotImplementedError(self.TOUCH)

    def tap_screen(self, x, y, *, hold_periods=3, until=None):
        raise NotImplementedError(self.TOUCH)

    # Between guides

    def _place(self):
        """Where the camera is: stock's UI word, menu flag and cursor row, and the open Focal page's kind,
        depth and picker (None while Focal is closed)."""
        stock = dict(ui_word=hex(self.ui_word()), menu_open=self.menu_open(), cursor_row=self.cursor_row())
        display, menu = self.focalized_ui_display, self.focalized_ui_menu
        if display is None or not display.owns_display(self.board):
            return dict(stock, focal=None)
        state = menu.state(self.board)
        return dict(stock, focal=dict(page=menu.page_kind(self.board), depth=state.depth, picker=state.picker))

    def at_shooting_screen(self):
        """REC with the stock menu and the Focal page closed: where every guide starts."""
        place = self._place()
        return (int(place['ui_word'], 16) & 0xff == self.catalog.data['modes']['record']
                and place['menu_open'] == 0 and place['focal'] is None)

    def return_to_shooting(self):
        """Press BACK until the shooting screen shows, each press waiting up to `WAIT` for the camera to leave
        its place. Native input only, recorded in no guide. Returns the places each press started from and
        the final place; RuntimeError when `RECOVERY_PRESSES` presses do not reach the shooting screen."""
        presses = []
        while not self.at_shooting_screen():
            before = self._place()
            if len(presses) == self.RECOVERY_PRESSES:
                raise RuntimeError(f'{self.BODY} camera did not return to the shooting screen after '
                                   f'{len(presses)} BACK presses: {before}')
            self._run(self._tap([KEYS['back']], self.HOLD))
            end = time.monotonic() + self.WAIT
            while self._place() == before and time.monotonic() < end:
                time.sleep(self.POLL)
            presses.append(before)
        return dict(presses=presses, place=self._place())

    def release_shutter(self):
        """Unchecked: S1 half press, S2 press, release both, then wait for `xpp_still_mains` to increase.
        Guides call shoot(). Returns (before, after)."""
        before = self.mod_value('xpp_still_mains')
        self._record('S1', True)
        self._record('S2', True)
        try:
            self._run(self._tap(list(SHUTTER), self.SHUTTER_HALF))
        finally:
            self._record('S2', False)
            self._record('S1', False)
        self.wait_until(lambda: self.mod_value('xpp_still_mains') > before, 'xpp_still_mains to increase',
                        seconds=self.STILL_TIMEOUT)
        return before, self.mod_value('xpp_still_mains')

    def shoot(self):
        """Take one still with the shutter button: refused until the shutter probe is recorded."""
        if SHUTTER_PROBE is None:
            raise NotImplementedError('S1/S2 over the USB debug-key path is unproven on the X-T3: run the '
                                      'probe_shutter job and record its result in usb_camera.SHUTTER_PROBE first')
        return self.release_shutter()
