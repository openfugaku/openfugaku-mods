"""X-Processor Pro walkthrough adapter on FujiMod's XPP graph board.

The board is strict (`exact` policy): an access to an undeclared device fails
the run. Inputs are physical: GPIO levels for the shutter button, the focus
selector and PLAY, at the lines the body's walkthrough catalog declares
(`inputs.gpio`). Screenshots are the LCD output the display device scans out
of what the firmware programmed. Photos are read from the card node the
firmware wrote. Nothing calls a guest function or writes guest memory.

Checkpoints are exact FujiMod board keyframes (device state, RAM, processors,
scheduler and shared wires) plus the adapter's host-side state; `resume`
continues from one on the board that took it. Photo information is the stock
PLAYINFO page reached with DISP/BACK; its OSD metadata record is not located, so
the shown dimensions come from the decoder's stream of the same card file.
"""
from contextlib import contextmanager
import hashlib
from io import BytesIO
from collections.abc import Mapping
from dataclasses import replace
import json
import os
from pathlib import Path
import struct

import numpy as np

from emulator.viewer.camera import Camera
from emulator.viewer.compiled_menu_evidence import CompiledMenuEvidence
from .inputs import XppAdcInputs
from .lens import Lens
from .mod_menu import MenuRowUnavailable, ModMenuNavigation
from .movie import Movie
from .stock_screens import StockScreens
from tools import stock_facts

# The CPU engine of a walkthrough board, Dynarmic by default because it is faster. It refuses
# store watches and block hooks, so a run that needs those names `unicorn` (`cpu_backend=`, or
# this variable for a whole process). A FujiMod built without Dynarmic runs the default on Unicorn.
CPU_BACKENDS = ('dynarmic', 'unicorn')
CPU_BACKEND_VARIABLE = 'X70_XPP_CPU_BACKEND'

LCD = 0
CARD_NODE = 'sd'
STEP = 1_000_000
# The board node of the I2C bus that carries the touch panel (the X-T20 is the one XPP body with one).
TOUCH_NODE = 'i2c1'
KEY_EVENT_ARGUMENTS = tuple(json.dumps({'Arm32': {'R': r}}) for r in (0, 1))

# Selector buttons on ADC channel 3: their calibrated bands come from the checked
# scanner rows and the runtime configuration store (see inputs.py). A body whose
# catalog names a control differently declares it in `inputs.roles` (the X-T2: q_button).
# Buttons wired to their own GPIO line instead of an ADC ladder: control id -> gpio_lines name.
GPIO_BUTTONS = {'playback_button': 'playback'}
MENU_CONTROLS = {'menu_ok': 'menu_ok_button', 'up': 'selector_up_button',
                 'down': 'selector_down_button', 'left': 'selector_left_button',
                 'right': 'selector_right_button', 'back': 'disp_back_button',
                 'quick': 'quick_menu_button'}
MENU_PRESS_INSTRUCTIONS = 30_000_000
OPTION_SETTLE_INSTRUCTIONS = 600_000_000  # about two camera seconds
MENU_RELEASE_INSTRUCTIONS = 60_000_000
FOCAL_PAGE_INSTRUCTIONS = 60_000_000   # Focalized UI's page publishing without a break after MENU
FOCAL_LEAVE_INSTRUCTIONS = 80_000_000  # a Focalized UI list moving out after MENU/OK
# A cursor step is one row. The X-T20 ADC key drops some 10M-instruction holds (2 of 22 I.Q.
# rows) but registered all 22 rows held 15M and released 10M; a selection-length hold (30M)
# lets the stock key autorepeat run past the target row (on the set-up page to CONNECTION
# SETTING, whose highlight returns the camera to REC). The moved cursor acknowledges each step
# by the end of its release.
CURSOR_PRESS_INSTRUCTIONS = 15_000_000
# The same step as virtual time: the scanner's autorepeat counts time, and an idle camera runs
# fewer instructions per tick. Measured on the X-T2 graph: 15M instructions spanned 21.5M ticks
# (0.45 s) while menus were drawn, and 58M ticks (1.2 s) on an idle BOOT SETUP page, where the
# repeat moved focus back (two rows in a three-row wrapping list). A step ends at whichever
# limit comes first.
CURSOR_PRESS_SECONDS = 0.45
CURSOR_RELEASE_INSTRUCTIONS = 10_000_000
# A capped hold checks its deadline this often.
HOLD_STEP = 1_000_000
CURSOR_MOVE_INSTRUCTIONS = 40_000_000
CURSOR_ATTEMPTS = 3
CURSOR_SETTLE_INSTRUCTIONS = 100_000_000
# The tab column's hold is the body catalog's execution.tab_press_instructions.


EXTENSION_PACK = 'LIB/EXTENSIO.BIN'     # FM_Extension_setDefaultPack in the X-Processor Pro mods


def _selected_backend(name=None):
    """The selected CPU engine: `name`, else the environment's, else Dynarmic."""
    name = name or os.environ.get(CPU_BACKEND_VARIABLE) or CPU_BACKENDS[0]
    if name not in CPU_BACKENDS:
        raise ValueError('Unknown walkthrough CPU engine: ' + repr(name))
    return name


def with_cpu_backend(definition, name):
    """`definition` with every processor on the CPU engine `name`."""
    processors = [{**processor, 'cpu_backend': name} for processor in definition.execution['processors']]
    return replace(definition, execution={**definition.execution, 'processors': processors})


def gpio_lines(inputs):
    """The catalog's GPIO input lines: (bank, bit) for the shutter stages and PLAY, low when
    pressed, and the focus selector's (bank, bit, level) rows per position (`mf` required).

    A body whose PLAY button is on an ADC ladder (the X-Pro2) declares no `playback` line."""
    gpio = inputs.get('gpio') if isinstance(inputs, Mapping) else None
    names = ('shutter_half', 'shutter_full')
    if not isinstance(gpio, Mapping) or set(gpio) - {'playback'} != {*names, 'focus'}:
        raise ValueError('Walkthrough catalog lacks its GPIO input lines')
    def line(value, levels=False):
        width = 3 if levels else 2
        if (not isinstance(value, (list, tuple)) or len(value) != width
                or any(type(v) is not int or not 0 <= v < 16 for v in value[:2])
                or levels and type(value[2]) is not bool):
            raise ValueError('Invalid walkthrough GPIO line: ' + repr(value))
        return tuple(value)
    focus = gpio['focus']
    if not isinstance(focus, Mapping) or 'mf' not in focus:
        raise ValueError('Walkthrough catalog lacks the focus selector MF lines')
    return ({name: line(gpio[name]) for name in (*names, 'playback') if name in gpio},
            {mode: tuple(line(row, True) for row in rows) for mode, rows in focus.items()})


def extension_pack(inventory):
    """An image build's extension pack where a card that no loader handed over keeps it.

    The release loader names the pack in FUJIMOD/SYSTEM to the running mods. This board starts
    from the composed boot image, past the loader, so the mods read their default pack
    (FM_Extension_setDefaultPack)."""
    if inventory.manifest['mode'] != 'image' or 'extensions' not in inventory.manifest:
        return {}
    return {EXTENSION_PACK: (Path(inventory.build) / inventory.manifest['extensions']['file']).read_bytes()}


def checkerboard(scene):
    """The ``(width, height, rgb)`` picture of a declared `inputs.stock_lens_scene`: grey squares of two levels."""
    width, height, square, levels = (scene[name] for name in ('width', 'height', 'square', 'levels'))
    if min(width, height, square) < 1 or len(levels) != 2 or not all(0 <= level <= 255 for level in levels):
        raise ValueError('A stock-lens scene is a checkerboard of two 8-bit levels')
    rows = [bytes(levels[(x // square + phase) % 2] for x in range(width) for _ in range(3)) for phase in (0, 1)]
    return width, height, b''.join(rows[y // square % 2] for y in range(height))


class XppCamera(Lens, Movie, ModMenuNavigation, CompiledMenuEvidence, Camera):
    # The focus and lens guides' board: the lens is always fitted, and the profile adds the declared
    # picture autofocus searches (`inputs.stock_lens_scene`).
    LENS_LINK_PROFILE = {'inputs': 'stock-lens'}
    LENS_LINK_GUIDES = frozenset({'focus', 'lens'})
    _entries = None         # _watch_entries: what to call at each address while a guide watches it

    def __init__(self, inventory, output, *, catalog, card_files=None, board_profile=None,
                 settings_capture=None, camera_settings=None, imaging_write_log=False, sensor_image=None,
                 sensor_light='rendered', ffboot=None, cpu_backend=None):
        """`ffboot` is an optional FujiMod card image (`ffboot.bin`, e.g. from
        `tools/sd_boot/xpp_mods.py card`): the board then starts as the F+D boot ROM
        leaves it (`card_definition`), as `tools/verify_xpp_sd_boot_emulator.py` does,
        instead of the flash start. `cpu_backend` names the CPU engine (`CPU_BACKENDS`)."""
        if inventory.manifest['mode'] == 'image':
            # An X-Processor Pro image build boots as the SD card its regions compose.
            if ffboot is not None:
                raise ValueError('An image build is its own card image')
            from tools.sd_boot.xpp_mods import ffboot_image
            ffboot = ffboot_image(inventory.manifest['target'], inventory.build)
        elif inventory.manifest['mode'] != 'stock':
            raise ValueError('Walkthroughs take mods only as an image build or a card image (ffboot=)')
        # The graph board always boots with the body's declared still sensor scene and models no
        # face results, so both still selections are already in effect; every other profile is refused.
        stock_lens = board_profile == self.LENS_LINK_PROFILE
        if (not stock_lens and board_profile not in (None, {'inputs': 'still-capture'}, {'inputs': 'ordinary-still'})
                or stock_lens and (inventory.manifest['mode'] != 'stock' or ffboot is not None)
                or settings_capture is not None):
            raise ValueError('Walkthroughs use the catalog graph and its declared settings only')
        lens_scene = catalog.data['inputs'].get('stock_lens_scene') if stock_lens else None
        if lens_scene is not None:
            if sensor_image is not None:
                raise ValueError('The stock-lens scene is the picture on the sensor')
            sensor_image = checkerboard(lens_scene)
        from tools.walkthroughs.fixtures import checked_files, file_identity
        card_files = checked_files({**extension_pack(inventory), **({} if card_files is None else card_files)})
        self.catalog, self.inventory = catalog, inventory
        self.stock_screens = StockScreens(catalog)
        self.symbols = catalog.stock_symbols()
        self.output = Path(output)
        self.facts = json.loads(stock_facts.firmware_file(catalog.entry, 'facts.json').read_text())['facts']
        observation = catalog.data['observation']
        self._ui_mode = self.facts['ui_mode']['value']
        self._marker_log = observation['marker_log']
        self._shutter_error = observation['shutter_error']
        self._lines, self._focus_lines = gpio_lines(catalog.data['inputs'])
        # Written into the settings records the firmware reads at power-on.
        settings = {**catalog.data['camera_settings'], **(camera_settings or {})}
        self._definition_inputs = (ffboot, dict(storage_profile='profile', camera_settings=settings,
                                                card_files=card_files), imaging_write_log)
        self.cpu_backend = _selected_backend(cpu_backend)
        self._cpu_backend_named = bool(cpu_backend or os.environ.get(CPU_BACKEND_VARIABLE))
        definition, assets, options = self._definition(sensor_image, sensor_light)
        self.ffboot_sha256 = None if ffboot is None else hashlib.sha256(bytes(ffboot)).hexdigest()
        self._adc_samples = list(options['xpp_adc']['samples'])
        self._register_units = [block['base'] for block in options['xpp_register_blocks']]
        self.options = dict(configuration_id=catalog.profile.boot_inputs['configuration_id'],
                            overlays=list(catalog.profile.boot_inputs['overlays']),
                            camera_settings=settings, execution_policy='exact')
        self.ticks_per_second = options['xpp_sub_cpu']['clock']['ticks_per_second']
        self._board_source = (definition, assets)
        self.board = self._new_board()
        self.guide, self._closed, self._focus = None, False, 'mf'
        self._input_scope = False   # no walkthrough input in progress (mod_menu._input)
        self._frames, self._start_tick = {}, 0
        for bank, bit, high in self._focus_lines['mf']:
            self._gpio((bank, bit), high)
        self.fixtures = [
            dict(description='Strict XPP graph-board cold boot of the registered update (exact policy)',
                 configuration=self.options['configuration_id'], overlays=self.options['overlays'],
                 limits=('Flash start from the registered sections and the captured loader handoff; '
                         if ffboot is None else
                         'Card (F+D) start: ffboot.bin at RAM 0, core 1 waiting for its SGI; the boot ROM '
                         'card read and ffsys.bin DDR set-up are not executed; ')
                        + 'device laws, timings and positions not measured on the camera are declared in the configuration',
                 **({} if ffboot is None else dict(ffboot_sha256=self.ffboot_sha256))),
            dict(description='Settings requested before cold boot', settings=settings,
                 limits='Written into the settings records the firmware reads at power-on'),
            dict(description='Focus selector at MF before power-on', gpio=[list(row) for row in self._focus_lines['mf']]),
            dict(description='Declared virtual scene on the sensor',
                 limits="The body's declared scene inputs: colour bars and a grey ramp, no optics or lens image")
            if lens_scene is None else
            dict(description='Declared stock-lens scene on the sensor', limits=lens_scene['basis']),
            dict(description='Declared preboot SD card files', files=file_identity(card_files),
                 limits='Initial media only; subsequent reads and writes execute stock FAT/SD code')]
        self._boot()
        self.fixtures[0]['evidence'] = self.boot_run
        from .focal_navigation import FocalMenuGraph
        native_menu = catalog.data.get('native_menu')
        words = data = None
        if inventory.manifest['mode'] == 'image':
            # The image's own menu table patches and the data objects they point into.
            from tools.sd_boot.xpp_mods import region_symbols
            words = inventory.manifest['words']
            ranges = [(int(region['address'], 16), int(region['address'], 16) + region['size'])
                      for region in inventory.manifest['regions']]
            data = region_symbols(inventory.path('mods.elf').read_bytes(), ranges)[1]
            self.symbols = {**self.symbols, **inventory.symbols}
        self.menu_graph = FocalMenuGraph(self.board, self.facts, labels=(native_menu or {}).get('labels'),
                                         words=words, data=data)
        from .focalized_ui_display import XppFocalizedUIDisplay
        # None in a build without the Focalized UI XPP root.
        self.focalized_ui_display = XppFocalizedUIDisplay.from_symbols(self.symbols)
        from .focalized_ui_menu import XppFocalizedUIMenu
        self.focalized_ui_menu = XppFocalizedUIMenu.from_symbols(self.symbols, inventory.action_choice_owners)
        self.mod_menu = None
        if inventory.manifest['mode'] == 'image':
            self._arm_mod_menu()
        if self.focalized_ui_menu is not None and self.mod_menu is not None:
            self.menu_graph.arm(self)
        from tools.bringup.reference_inputs import _catalog_controls
        selected = _catalog_controls(catalog.entry, root=catalog.root)
        if selected is None:
            raise ValueError('Firmware has no catalog control documents')
        self.inputs = XppAdcInputs(self.board, selected['physical_controls'], selected['control_ids'],
                                   self.facts['cfgdata_location'], self._adc_samples,
                                   firmware_id=catalog.firmware_id, body_id=catalog.data['body_id'],
                                   connections=selected['body']['connections'])
        # The state after cold boot to a drawn REC screen, before any guide: roots that share
        # these inputs resume from it instead of booting again.
        self._base = self.checkpoint()

    # Execution

    def _definition(self, sensor_image, sensor_light='rendered'):
        """The exact graph (definition, assets, options) with `sensor_image` on the sensor."""
        from tools.emulator.prepare.xpp import card_definition, graph_definition
        ffboot, start, imaging_write_log = self._definition_inputs
        start = dict(start, sensor_image=sensor_image, sensor_light=sensor_light)
        if ffboot is None:
            definition, assets, options = graph_definition(self.catalog.profile, **start)
        else:
            definition, assets, options = card_definition(self.catalog.profile, bytes(ffboot), **start)
        if imaging_write_log:
            imaging = [node for node in definition.devices['nodes'] if node['name'] == 'imaging']
            if len(imaging) != 1:
                raise ValueError('The graph has no single imaging control node')
            imaging[0]['model']['write_log'] = True
        return with_cpu_backend(definition, self.cpu_backend), assets, options

    def _new_board(self):
        from fujimod.emulator.board import make_board

        try:
            board = make_board(*self._board_source)
        except Exception as error:
            if self._cpu_backend_named or 'requires the Cargo dynarmic feature' not in str(error):
                raise
            self.cpu_backend = 'unicorn'
            definition, assets = self._board_source
            self._board_source = (with_cpu_backend(definition, self.cpu_backend), assets)
            board = make_board(*self._board_source)
        board.set_execution_policy('exact')
        board.native_storage_nodes = {'sd-host': CARD_NODE}
        return board

    def _gpio(self, line, high):
        self.board.native.xpp_gpio_input('gpio', *line, high)

    def stock_address(self, name):
        """A located stock address from the mod target (decomp/mods/targets/<id>.json)."""
        target = self.catalog.root / 'decomp/mods/targets' / f'{self.catalog.firmware_id}.json'
        return int(json.loads(target.read_text())['symbols'][name], 16)

    @contextmanager
    def count_entries(self, names):
        """Count the calls of these stock routines while the block runs: `{name: calls}`."""
        counts = dict.fromkeys(names, 0)

        def counting(name):
            def entered(core):
                counts[name] += 1
            return entered

        with self._watch_entries({self.stock_address(name): counting(name) for name in names}):
            yield counts

    @contextmanager
    def record_argument(self, name, register):
        """Record `register` at each call of a linked mod routine while the block runs."""
        from fujimod.emulator.registers import NAMES

        values = []
        with self._watch_entries({self.symbols[name] & ~1: lambda core: values.append(
                self.board.cpus[core].reg_read(NAMES[register]))}):
            yield values

    @contextmanager
    def _watch_entries(self, entries):
        """Call `entries[address](core)` each time a core reaches one of these addresses."""
        self._entries = entries
        for core in (0, 1):
            self.board.native.instruction_points(core, sorted(entries))
        try:
            yield
        finally:
            self._entries = None
            for core in (0, 1):
                self.board.native.instruction_points(core, [])

    def _run_watching(self, instructions):
        """The run stops at each watched entry: go on until all `instructions` ran."""
        board = self.board
        end = board.instructions + instructions
        while board.failure is None and board.instructions < end:
            before = board.instructions
            board.run(end - before)
            stopped = False
            while (event := board.native.instruction_event()) is not None:
                core, pc = event
                self._entries[pc & ~0x40000000](core)
                board.native.instruction_resume(core, pc)
                stopped = True
            if not stopped and board.instructions == before:
                return

    def _run(self, instructions):
        """Run with strict failure checks, keeping the newest frame of each output."""
        board = self.board
        if self._entries is None:
            board.run(instructions)
        else:
            self._run_watching(instructions)
        if board.failure is not None:
            raise RuntimeError(f'Strict execution failed: {board.failure}')
        for output, sequence, width, height, rgba in board.native.take_frames():
            self._frames[output] = (sequence, width, height, bytes(rgba), board.virtual_ticks)
            if self.guide is not None and output == LCD:
                self.guide.frame(self._frame(output), self._seconds())

    def settled_picture(self, instructions):
        """The LCD after the camera ran on for `instructions` with its inputs as they are."""
        self._run(instructions)
        return self.capture()

    def wait_until(self, predicate, description, *, instruction_limit=None, seconds=None,
                   until_tick=None, track_frames=True, max_run_instructions=None, ignored_devices=()):
        """Run until ``predicate()`` is truthy, accepting the other cameras' wait options.

        The predicate is evaluated after every run step of at most STEP instructions
        (``max_run_instructions`` lowers it), so a pure clock wait (``until_tick``) sees its
        tick within one step. Frames are always taken: ``track_frames`` and
        ``ignored_devices`` only tune the native passive wait of other cameras."""
        del until_tick, track_frames, ignored_devices
        if instruction_limit is None and seconds is None:
            instruction_limit = self.catalog.data['execution']['max_render_instructions']
        deadline = None if seconds is None else self.board.virtual_ticks + round(seconds * self.ticks_per_second)
        end = None if instruction_limit is None else self.board.instructions + instruction_limit
        step = STEP if max_run_instructions is None else max(1, min(STEP, max_run_instructions))
        while True:
            value = predicate()
            if value:
                return value
            if ((end is not None and self.board.instructions >= end)
                    or (deadline is not None and self.board.virtual_ticks >= deadline)):
                raise TimeoutError('Walkthrough timed out waiting for ' + description)
            self._run(step)

    def touch_screen(self, phase, x, y):
        """One finger's `phase` (start, move, end) at screen pixel `x`, `y`, on the touch panel's
        I2C bus. The panel reports at 100 Hz; callers wait between inputs."""
        phases = dict(start='Down', move='Move', end='Up')
        if phase not in phases:
            raise ValueError('Touch phase must be start, move, or end')
        if self.guide is not None:
            self.guide.touch(phase, x, y, self._seconds())
        self.board.native.touch_script(TOUCH_NODE, json.dumps([
            dict(tick=self.board.virtual_ticks, contact=0, phase=phases[phase], x=x, y=y)]))

    def _seconds(self):
        return (self.board.virtual_ticks - self._start_tick) / self.ticks_per_second

    def mode(self):
        return self.board.read_memory(self._ui_mode, 1, 0)[0]

    @property
    def playback_ui_mode(self):
        """The ui_mode value of playback."""
        return self.catalog.modes['play']

    def render_probe(self):
        """The stock UI state the shared guides poll, as the other cameras report it:
        ``ui_mode``; ``current_page``, the UILIB screen shown (``osd_current_screen``, the
        UILIB_SUB_SCR number); and ``ui_idle``, no mode change pending (ui_mode + 3, the
        byte the pending-mode commit copies into ui_mode on X-Processor Pro)."""
        pending = self.board.read_memory(self._ui_mode + 3, 1, 0)[0]
        screen = self.symbols.get('osd_current_screen')
        page = (int.from_bytes(bytes(self.board.read_memory(screen, 2, 0)), 'little')
                if screen is not None else None)
        return dict(ui_mode=self.mode(), current_page=page, ui_idle=pending == 0)

    def menu_state(self):
        """The menu-readiness sample the shared guides wait on, shaped as the other cameras'
        session sample: ``navigation.ready`` in REC or playback with no mode change pending,
        ``ui.busy`` while a mode change is pending, and ``ui.pending`` while Focalized UI has
        passed MENU to stock and waits for stock's menu to open."""
        probe = self.render_probe()
        modes = (self.catalog.modes['record'], self.catalog.modes['play'])
        pending = self.symbols.get('xpp_focal_pending')
        focal_pending = (pending is not None
                         and int.from_bytes(bytes(self.board.read_memory(pending, 4, 0)), 'little') != 0)
        return dict(navigation=dict(ready=probe['ui_mode'] in modes and probe['ui_idle']),
                    ui=dict(busy=not probe['ui_idle'], pending=focal_pending))

    def _wait_menu(self, predicate):
        """Run until ``predicate(menu_state())`` holds; return that state."""
        def ready():
            state = self.menu_state()
            return state if predicate(state) else None
        return self.wait_until(ready, 'menu ready after input')

    def markers(self):
        log = self._marker_log
        count = struct.unpack('<I', bytes(self.board.read_memory(log + 0x20, 4, 0)))[0]
        data = bytes(self.board.read_memory(log + 0x24, 12 * count, 0))
        return [struct.unpack_from('<I', data, 12 * i)[0] for i in range(count)]

    def _check_shutter(self):
        if self.board.read_memory(self._shutter_error, 1, 0)[0]:
            raise RuntimeError('imgdc reported a shutter sequence error (REC re-initializes, then '
                               'TURN OFF THE CAMERA AND TURN ON AGAIN)')

    def _boot(self):
        budget = self.catalog.data['boot']['budget']
        record = self.catalog.modes['record']
        self.wait_until(lambda: self.mode() == record, 'REC after a cold boot', instruction_limit=budget)
        rec_at = self.board.instructions
        # The REC screen follows the mode change; the first scanned-out frames are black.
        # A mod overlay can turn the OSD group on over the start-up screen
        # (UILIB_SUB_SCR_COMMON_OSD_OFF), before the camera takes input: the stock
        # screen must also have drawn the REC sub-screen it requested.
        self.wait_until(lambda: self.stock_screens.rec_ready(self.board, self._drawn()), 'a drawn REC screen',
                        instruction_limit=budget)
        self.boot_run = dict(rec_instructions=rec_at, drawn_instructions=self.board.instructions,
                             virtual_ticks=self.board.virtual_ticks)

    def _drawn(self):
        """The REC screen is drawn: a non-black LCD frame with the display's OSD layer
        group on (+0x000 bit 2). Entering REC, the firmware shows the live-view plane
        with the OSD group still off (+0x000 = 0x1010101) before it draws the screen."""
        frame = self._frames.get(LCD)
        return frame is not None and any(frame[3][0::4]) and self._osd_group_on()

    def video_plane(self, *, pixels=True):
        """The LCD's programmed video plane, as the shared main-image reader reports it."""
        from .display_planes import output_words, video_plane
        return video_plane(self.board, output_words(self.board, LCD), pixels=pixels)

    def osd_plane(self):
        """The OSD pixels the LCD lays over its video plane (height x width x RGBA)."""
        from .display_planes import osd_plane, output_words
        return osd_plane(self.board, output_words(self.board, LCD))

    def _osd_group_on(self):
        # One state per display-output node in graph order: display0 is the LCD (output 0),
        # display1 the second output.
        states = json.loads(self.board.native.device_states('xpp-display-output'))
        if len(states) <= LCD:
            raise RuntimeError('The board has no LCD display output')
        control = dict(states[LCD]['words']).get(0, 0)
        return bool(control & 1 << 2)

    def execution_provenance(self):
        mode = 'strict' if self.board.execution_policy == 'exact' else 'discovery'
        record = dict(execution_mode=mode, substitutions=[], continuations=[],
                      started_from=dict(kind='cold', execution_mode=mode, ancestry=[]))
        if origin := getattr(self, '_walkthrough_checkpoint_origin', None):
            from copy import deepcopy
            current = record['started_from']['ancestry']
            record['started_from'] = deepcopy(origin)
            record['started_from']['ancestry'].extend(row for row in current
                                                      if row not in record['started_from']['ancestry'])
        return record

    def check(self, state):
        if state.get('failure') or state.get('execution_error'):
            raise RuntimeError(str(state.get('failure') or state['execution_error']))
        return state

    # Recording

    def start_recording(self, guide):
        self.guide, self._closed = guide, False
        self._start_tick = self.board.virtual_ticks
        guide.report['fixtures'].extend(self.fixtures)
        guide.report['profile'] = self.options
        # Mod-row commits and their verified postconditions (ModMenuNavigation, CompiledMenuEvidence).
        self._option_candidates = []
        guide.report['option_commits'] = []
        guide.report['option_checks'] = []
        guide.report['limits'] = ('XPP graph-board execution under the exact policy; screenshots are the LCD '
                                  'output scanned out of what the firmware programmed. Emulator execution is '
                                  'not a physical-camera observation.')

    def begin_segment(self):
        self._start_tick = self.board.virtual_ticks

    def _frame(self, output=LCD):
        from fujimod.recording import Frame
        _, width, height, rgba, _ = self._frames[output]
        pixels = np.frombuffer(rgba, np.uint8).reshape(height, width, 4)
        return Frame.rgb(width, height, pixels[:, :, :3].tobytes())

    def failure_frame(self):
        """Return the most recent LCD scanout without advancing the camera."""
        return self._frame(LCD) if LCD in self._frames else None

    def capture(self, *, pixels=None):
        """The LCD after the last input, once its content is quiet: no new frame sequence for
        1 s of guest time, or the newest frame after 2 s (live view keeps changing). The
        display scans out every vsync; its sequence advances only when the content changes.
        After a run of X-T20 cursor steps the menu catches up in redraws up to 0.6 s apart,
        so a shorter quiet window captures an intermediate row.

        ``pixels`` optionally qualifies the settled PNG; a rejected frame waits for a newer
        matching frame, as the X70 adapter's capture predicate does."""
        return self._capture(pixels=pixels)

    def _capture(self, *, allow_selection_change=False, screens=None, selection_guard=None, pixels=None):
        """Settle and return the LCD scanout frame; shared guide helpers call this directly.

        ``allow_selection_change`` and ``screens`` are accepted for adapter compatibility: XPP
        captures do not qualify menu selection or screens separately, and frames are taken on
        every run step. ``selection_guard`` must hold while the frame settles. ``pixels`` is a
        callable on the PNG bytes."""
        del allow_selection_change, screens
        if pixels is not None and not callable(pixels):
            raise ValueError('Capture pixels predicate must be callable')
        since, quiet, longest = (self.board.virtual_ticks, self.ticks_per_second,
                                 self.ticks_per_second * 2)
        last = [self._lcd_sequence(), since]
        checked = [None, False]
        def settled():
            if selection_guard is not None and not selection_guard():
                raise RuntimeError('Native menu left its required screenshot context')
            frame = self._frames.get(LCD)
            now = self.board.virtual_ticks
            if frame is not None and frame[0] != last[0]:
                last[:] = frame[0], now
            if frame is None or not (now - last[1] >= quiet or now - since >= longest):
                return False
            if pixels is not None:
                if checked[0] is not frame:
                    checked[:] = frame, bool(pixels(self._frame(LCD).png()))
                if not checked[1]:
                    return False
            return True
        self.wait_until(settled, 'an LCD frame', seconds=5)
        sequence, width, height, _, tick = self._frames[LCD]
        if self.guide is not None:
            self.guide.report.setdefault('captures', []).append(dict(
                output=LCD, sequence=sequence, width=width, height=height, frame_tick=tick,
                instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks))
        return self._frame(LCD)

    def stop_recording(self):
        self._closed = True

    @property
    def base(self):
        """The checkpoint after boot and shared preparation, before any guide."""
        return self._base

    def checkpoint(self):
        """Retain one owner-bound exact board keyframe and the host-side state."""
        from copy import deepcopy
        from tools.walkthroughs.execution import checked
        return dict(board_owner=self.board, board=self.board.checkpoint(),
                    execution=deepcopy(checked(self.execution_provenance())),
                    frames=dict(self._frames), focus=self._focus, start_tick=self._start_tick,
                    last_photo=deepcopy(getattr(self, '_last_photo', None)),
                    fixtures=deepcopy(self.fixtures), adc_levels=list(self.inputs.levels))

    def resume(self, snapshot, output):
        """Continue from a checkpoint() in a new output, as a freshly opened camera.

        Only between recordings: the board and every device return to the captured
        state; per-guide observation state starts empty."""
        if self.guide is not None and not self._closed:
            raise RuntimeError('Resume requires the previous recording to be stopped')
        from copy import deepcopy
        from tools.walkthroughs.execution import checkpoint_origin
        origin = checkpoint_origin(snapshot['execution'])
        board = snapshot['board_owner']
        board.restore_checkpoint(snapshot['board'])
        self._bind_board(board, snapshot['adc_levels'])
        self._walkthrough_checkpoint_origin = origin
        self.output = Path(output)
        self.guide, self._closed = None, False
        self._frames = dict(snapshot['frames'])
        self.photo_store.invalidate()
        self._focus, self._start_tick = snapshot['focus'], snapshot['start_tick']
        self.fixtures = deepcopy(snapshot['fixtures'])
        self._last_photo = deepcopy(snapshot['last_photo'])
        return self

    def _bind_board(self, board, adc_levels):
        self.board = board
        self.menu_graph.board = board
        if self.mod_menu is not None:
            self.mod_menu.read = board.read_memory
        self.inputs.board = board
        self.inputs.levels = list(adc_levels)
        self.inputs._held = None

    def set_scene_rgb(self, width, height, rgb, *, white_luminance=None):
        """Put an RGB picture on the sensor in place of the declared virtual scene.

        The X-Processor Pro imaging model takes its picture when the graph is built, so the
        camera cold-starts a graph with the picture, keeping the SD medium (`restart_with_sd_card`):
        a guide sets its scene as a fixture, before the settings it then chooses."""
        if white_luminance is not None:
            raise ValueError('The X-Processor Pro sensor picture is rendered sRGB; it takes no white luminance')
        definition, assets, _ = self._definition((width, height, bytes(rgb)))
        self._board_source = (definition, assets)
        self.restart_with_sd_card(description='Cold start with the scene on the sensor and the retained SD card')
        return dict(scene='external-rgb', width=width, height=height)

    def restart_with_sd_card(self, *, description='Cold start with the retained SD card'):
        """Cold-start a fresh exact graph with the firmware-written SD medium."""
        from tools.emulator.prepare.card import CardFiles, retain_card_media

        guide = self.guide
        if self.inventory.manifest['mode'] != 'image' or guide is None or guide._recording:
            raise ValueError('Restarting requires a declared image-mode guide fixture')
        old = self.board
        card = CardFiles.for_board(old)
        self.wait_until(lambda: not card.state()['busy'], 'the SD card idle before restart', seconds=5)
        elapsed = old.virtual_ticks - self._start_tick
        fresh = self._new_board()
        try:
            retain_card_media(old, fresh)
        except Exception:
            fresh.close()
            raise
        self._bind_board(fresh, self._adc_samples)
        self._frames, self._start_tick = {}, fresh.virtual_ticks - elapsed
        self.photo_store.invalidate()
        self._last_photo = None
        for bank, bit, high in self._focus_lines[self._focus]:
            self._gpio((bank, bit), high)
        self._boot()
        guide.report['fixtures'].append(dict(description=description,
            evidence=self.boot_run, limits='Fresh graph and configured internal flash; the SD medium is retained.'))

    # Camera actions

    def start_scene(self):
        """The declared virtual scene is on the sensor from power-on."""

    def prepare_still_capture(self):
        """Still capture reads the same declared scene; there is no other sensor input to select."""

    def half_press_shutter(self, *, capture=True):
        """Pulse S1 through the declared shutter-half GPIO line without taking a shot.

        A caller whose next step photographs the same screen passes False, so the press does
        not spend a frame on it."""
        from contextlib import nullcontext
        with self.guide.action(capture=capture) if self.guide is not None else nullcontext():
            if self.guide is not None:
                self.input_index = self.guide.input('shutter_button', True, self._seconds())
            self._gpio(self._lines['shutter_half'], False)
            try:
                self._run(40 * STEP)
            finally:
                self._gpio(self._lines['shutter_half'], True)
                if self.guide is not None:
                    self.guide.input('shutter_button', False, self._seconds())
            if capture:
                self._capture(allow_selection_change=True)

    # Walkthrough focus modes and the focus selector positions of the body catalog.
    FOCUS_POSITIONS = {'afs': 'S', 'afc': 'C', 'mf': 'M'}

    def _focus_key(self, mode):
        """The scanner physical key of a focus selector position, from the body's controls
        catalog (position -> debug key) and the generated scanner rows."""
        behavior = self.inputs.controls['focus_mode_selector']['behavior']
        names = [position['key']['name'] for position in behavior['positions']
                 if position['id'] == self.FOCUS_POSITIONS[mode]]
        keys = {row['scanner']['witness']['physical_key'] for row in self.inputs.rows
                if names and row.get('debug_key') == names[0]
                and isinstance(row.get('scanner'), Mapping) and isinstance(row['scanner'].get('witness'), Mapping)}
        if len(keys) != 1:
            raise ValueError('Focus selector position has no single scanner key: ' + mode)
        return keys.pop()

    def set_focus_mode(self, mode):
        """Move the focus selector; returns once the stock scanner reports the position's key."""
        if mode not in self._focus_lines or mode not in self.FOCUS_POSITIONS:
            raise ValueError('Unsupported focus selector position: ' + str(mode))
        if mode == self._focus:
            return
        key = self._focus_key(mode)

        def apply():
            for bank, bit, high in self._focus_lines[mode]:
                self._gpio((bank, bit), high)
            return dict(physical_key=key)
        self._accepted(apply, 1, 'focus selector ' + mode, 1)
        self._focus = mode

    def _press(self, control, lines, hold_instructions):
        if self.guide is not None:
            self.guide.input(control, True, self._seconds())
        for line in lines:
            self._gpio(line, False)
        self._run(hold_instructions)
        for line in reversed(lines):
            self._gpio(line, True)
        if self.guide is not None:
            self.guide.input(control, False, self._seconds())

    def _press_button(self, identifier):
        """Press and release a button on its own GPIO line, or on the ADC ladder of a body
        that declares no line for it."""
        line = self._lines.get(GPIO_BUTTONS[identifier])
        if line is None:
            self._press_control(identifier)
        else:
            self._press(identifier, [line], 40 * STEP)

    # Stock menu navigation

    def _press_control(self, control_id, press_instructions=MENU_PRESS_INSTRUCTIONS,
                       release_instructions=MENU_RELEASE_INSTRUCTIONS, *, hold_seconds=None):
        """Hold one calibrated ADC button, then release it to the channel's rest level.

        `hold_seconds` also ends the hold after that much virtual time."""
        if self.guide is not None:
            self.input_index = self.guide.input(control_id, True, self._seconds())
        held = self.inputs.press(control_id)
        try:
            if hold_seconds is None:
                self._run(press_instructions)
            else:
                end = self.board.instructions + press_instructions
                deadline = self.board.virtual_ticks + round(hold_seconds * self.ticks_per_second)
                while self.board.instructions < end and self.board.virtual_ticks < deadline:
                    self._run(min(HOLD_STEP, end - self.board.instructions))
        finally:
            self.inputs.release()
            self._run(release_instructions)
            if self.guide is not None:
                self.guide.input(control_id, False, self._seconds())
        return held

    def _menu_control(self, key):
        """The body control for a menu key: its `inputs.roles` entry, else the X-T20 name.

        The Fn button has no common name, so a body declares it (`inputs.roles.fn`); the
        catalog generator then locates its assignment slot (`observation.fn_selector`)."""
        roles = self.catalog.data['inputs'].get('roles', {})
        if key == 'fn' and key not in roles:
            raise ValueError('The walkthrough catalog declares no Fn button (inputs.roles.fn)')
        if key not in MENU_CONTROLS and key != 'fn':
            raise ValueError('Unsupported menu control: ' + str(key))
        return roles.get(key) or MENU_CONTROLS[key]

    def _press_menu_key(self, control, press_instructions=MENU_PRESS_INSTRUCTIONS):
        self._press_control(self._menu_control(control), press_instructions)

    def open_quick_menu(self):
        """Open the native Q screen, whose rows are composed from saved assignments."""
        table = self.menu_graph.nodes[2]['address']

        def opened():
            location = self.menu_graph.current_location()
            return location is not None and location[0] == table

        with self.guide.action():
            self.set_input(self._menu_control('quick'), 'pressed', edge=True)
            self.set_input(self._menu_control('quick'), 'released', edge=False)
        self.wait_until(opened, 'the native Q menu', seconds=5)

    def close_quick_menu(self):
        """Confirm the live Q values and return to REC."""
        with self.guide.action(navigation=True, capture=False):
            self.set_input(self._menu_control('menu_ok'), 'pressed', edge=True)
            self.set_input(self._menu_control('menu_ok'), 'released', edge=False)
        self.wait_until(lambda: self.menu_graph.current_location() is None, 'Q closed', seconds=5)
        self.return_to_shooting()

    def select_q_tile(self, row, column):
        """Move the native Q cursor with single selector presses."""
        from tools.walkthroughs.target import stock_setting_ids

        rows, columns = 4, 4
        if type(row) is not int or type(column) is not int or not 1 <= row <= rows or not 1 <= column <= columns:
            raise ValueError('Q position is outside the native grid')
        location = self.menu_graph.current_location()
        if location is None:
            raise ValueError('Open Q or EDIT/SAVE QUICK MENU before choosing a tile')
        table, cursor = location
        setting = stock_setting_ids(self.catalog.firmware_id)['UI_SETP_Q_MENU']
        if (table != self.menu_graph.nodes[2]['address']
                and self.menu_graph.current()['table']['setting'] != setting):
            raise ValueError('Open Q or EDIT/SAVE QUICK MENU before choosing a tile')
        visited = []
        with self.guide.action(navigation=True, capture=False):
            while 0 <= cursor < rows * columns and cursor not in visited:
                current_row, current_column = divmod(cursor, columns)
                if (current_row + 1, current_column + 1) == (row, column):
                    return
                visited.append(cursor)
                if current_column + 1 != column:
                    direction = 'right' if current_column + 1 < column else 'left'
                else:
                    direction = 'down' if current_row + 1 < row else 'up'
                control = self._menu_control(direction)
                try:
                    self.set_input(control, 'pressed', edge=True)
                finally:
                    self.set_input(control, 'released', edge=False)
                def moved():
                    current = self.menu_graph.current_location()
                    return current if current != location else None

                current = self.wait_until(moved, f'Q cursor to move {direction} from tile {cursor}', seconds=3)
                if current[0] != table:
                    raise AssertionError(f'{direction} left the native Q grid')
                location = current
                cursor = current[1]
        raise AssertionError(f'Could not reach Q tile {row}, {column} from {visited}: {cursor}')

    def register_unit(self, base):
        """The words the firmware wrote to one declared register block, by offset."""
        states = json.loads(self.board.native.device_states('xpp-register-block'))
        if len(states) != len(self._register_units):
            raise ValueError('The board reports other register blocks than it declares')
        return {int(offset): word for offset, word in states[self._register_units.index(base)]['words'].items()}

    def set_dial(self, control_id, position_id, settle_instructions=MENU_RELEASE_INSTRUCTIONS):
        """Turn a positioned dial (EV, shutter speed, drive) or the auto lever to one declared position."""
        if self.guide is not None:
            self.guide.input(control_id, True, self._seconds())
        moved = self.inputs.set_position(control_id, position_id)
        self._run(settle_instructions)
        if self.guide is not None:
            self.guide.input(control_id, False, self._seconds())
        return moved

    def turn_dial(self, control_id, steps, settle_instructions=MENU_RELEASE_INSTRUCTIONS):
        """Turn an endless command dial by firmware steps; a positive count is the increase
        direction. The steps are queued on the board's dial model at the declared phase pace; the
        firmware's own polling decodes them into key events."""
        if self.guide is not None:
            self.guide.input(control_id, True, self._seconds())
        queued = self.inputs.turn_dial(control_id, steps)
        self._run(settle_instructions)
        if self.guide is not None:
            self.guide.input(control_id, False, self._seconds())
        return queued

    def _lcd_sequence(self):
        return self._frames.get(LCD, (0,))[0]

    def _wait_menu_state(self, predicate, description, *, after_sequence):
        def ready():
            state = self.menu_graph.current()
            return state if state is not None and predicate(state) else None
        self.wait_until(ready, description)
        def drawn_again():
            current = self.menu_graph.current()
            frame = self._frames.get(LCD)
            return (current if current is not None and predicate(current) and frame is not None
                    and frame[0] > after_sequence else None)
        return self.wait_until(drawn_again, description + ' and a newer LCD frame')

    def _open_stock_menu(self):
        """Press MENU/OK over the live view and return the state of the menu once it takes keys.

        Stock's menu opens first and Focalized UI's page follows; a key pressed between the two is lost.
        The page publishes its rows again while it comes in, so its publication has to last."""
        self._await_settings()
        graph, sequence, since = self.menu_graph, self._lcd_sequence(), None
        self._press_menu_key('menu_ok')
        state = self._wait_menu_state(lambda current: True, 'the stock menu', after_sequence=sequence)
        if graph.focal is None or not (ready := self.symbols.get('xpp_focal_own_ready')):
            return state
        def settled():
            nonlocal since
            if not (graph.focal_open() and self.word(ready) and graph.focal.seen()):
                since = None
                return None
            since = self.board.instructions if since is None else since
            return graph.current() if self.board.instructions - since >= FOCAL_PAGE_INSTRUCTIONS else None
        return self.wait_until(settled, "Focalized UI's menu page")

    def _open_menu_root(self, root_kind, *, acknowledge_press=False):
        """Open the stock menu on one declared tab page: MENU/OK unless it is open, then LEFT
        to the tab column, DOWN/UP to the tab's row and RIGHT into the page."""
        graph = self.menu_graph
        _, tab_index = graph.tab_row(root_kind)
        root, tabs = graph.nodes[root_kind]['address'], graph.nodes[0]['address']
        state = graph.current()
        if state is None:
            state = self._open_stock_menu()
        for _ in range(4):
            if state['table']['address'] in (root, tabs):
                break
            sequence = self._lcd_sequence()
            self._press_menu_key('left')
            state = self._wait_menu_state(
                lambda current: current['table']['address'] != state['table']['address'],
                'the previous stock menu page', after_sequence=sequence)
        if state['table']['address'] == root:
            return state
        if state['table']['address'] != tabs:
            raise ValueError('Stock menu did not reach its tab column')
        # One row per press: with a selection-length hold the key autorepeat can run the
        # cursor past the tab and wrap the column.
        self._move_menu_cursor(tab_index, self.catalog.data['execution']['tab_press_instructions'],
                               acknowledge_press=acknowledge_press)
        sequence = self._lcd_sequence()
        self._press_menu_key('right')
        if graph.focal_open():
            state = self._wait_menu_state(lambda current: current['table']['address'] != tabs,
                                          'the rows beside the tab rail', after_sequence=sequence)
            return self._focus_tab_section(state, root)
        return self._wait_menu_state(lambda current: current['table']['address'] == root,
                                     'the checked menu page', after_sequence=sequence)

    def _focus_tab_section(self, state, root):
        """Move Focalized UI's focus down its list to a row of the tab table `root`.

        The grouped list holds the rows of every shooting tab, and RIGHT from the rail returns to the row
        the focus left, which another tab may own. The list wraps, so the search ends after one lap."""
        start = (state['table']['address'], state['cursor'])
        while state['table']['address'] != root:
            state = self._step_focal_focus(state, 'down', f'a row of tab table {root:#x}')
            if (state['table']['address'], state['cursor']) == start:
                raise MenuRowUnavailable(f'The list has no row of tab table {root:#x}')
        self._run(CURSOR_RELEASE_INSTRUCTIONS)
        return state

    def _move_menu_cursor(self, target, press_instructions=CURSOR_PRESS_INSTRUCTIONS, *,
                          acknowledge_press=False):
        state = self.menu_graph.current()
        if state is None:
            raise ValueError('Menu cursor movement requires an open stock menu')
        if type(target) is not int or not 0 <= target < len(state['table']['rows']):
            raise ValueError('Requested menu row is outside its checked table')
        if self.menu_graph.focal_open():
            self._move_focal_focus(state, target)
            return
        # The firmware skips rows that are unavailable in the current state (DR200/DR400 at
        # base ISO, for example), so one press may move the cursor by more than one row. Keep
        # one direction; a repeated cursor means the row is not selectable now. The tab column
        # wraps at its ends, so it takes the shorter way round; past a page's first or last
        # row the cursor continues on the neighboring tab page instead.
        down, up = (0, 1) if state['cursor'] < target else (1, 0)
        if not acknowledge_press and state['table']['address'] == self.menu_graph.nodes[0]['address']:
            rows = len(state['table']['rows'])
            down, up = (target - state['cursor']) % rows, (state['cursor'] - target) % rows
        direction = 'down' if down <= up else 'up'
        pointer = state['table']['address']
        visited = {state['cursor']}
        while state['cursor'] != target:
            before = state['cursor']
            def moved():
                current = self.menu_graph.current()
                return (current if current is not None and (current['table']['address'] != pointer
                        or current['cursor'] != before) else None)
            # The key scanner drops a press that arrives while a page is redrawn (a tab step
            # redraws the whole page for ~180M instructions); a dropped press moves nothing,
            # so the screen settles and the key is pressed again.
            for attempt in range(CURSOR_ATTEMPTS):
                if attempt:
                    self._settle_lcd(quiet=CURSOR_SETTLE_INSTRUCTIONS)
                control = self._menu_control(direction)
                if acknowledge_press:
                    try:
                        self.set_input(control, 'pressed', edge=True)
                    finally:
                        self.set_input(control, 'released', edge=False)
                else:
                    self._press_control(control, press_instructions, CURSOR_RELEASE_INSTRUCTIONS,
                                        hold_seconds=CURSOR_PRESS_SECONDS)
                try:
                    state = self.wait_until(moved, 'native menu cursor movement',
                                            instruction_limit=CURSOR_MOVE_INSTRUCTIONS)
                    break
                except TimeoutError as error:
                    if attempt == CURSOR_ATTEMPTS - 1:
                        if acknowledge_press:
                            raise MenuRowUnavailable(
                                f'Native cursor did not reach row {target} after acknowledged inputs'
                            ) from error
                        raise
            # Past the last available row a page continues on the next tab page.
            if state['table']['address'] != pointer or (
                    state['cursor'] != target and state['cursor'] in visited):
                raise MenuRowUnavailable(f'Menu row {target} is not selectable in the current state')
            visited.add(state['cursor'])

    def _focus_name(self):
        """The focused row's caption as the page draws it, for a report."""
        seen = self.menu_graph.focal.seen()
        return None if seen is None else self.menu_graph.focal.text(seen.focused_label)

    def _move_focal_focus(self, state, target):
        """Move Focalized UI's focus to row `target` of the focused row's table.

        One list can hold several tables' rows, in an order of its own, and it wraps at its ends: the
        focus goes on in one direction, for one lap at most."""
        pointer = state['table']['address']
        direction = 'down' if state['cursor'] < target else 'up'
        start = place = (pointer, state['cursor'])
        listed = [self._focus_name()]
        while place != (pointer, target):
            state = self._step_focal_focus(state, direction, f'row {target}')
            place = (state['table']['address'], state['cursor'])
            if place == start:
                raise MenuRowUnavailable(f'Menu row {target} of {pointer:#x} is not listed among {listed}')
            listed.append(self._focus_name())
        # The page draws the focus before it takes the next key.
        self._run(CURSOR_RELEASE_INSTRUCTIONS)

    def _tap_focal_key(self, direction):
        """Press one key only until stock's scanner takes it. Focalized UI repeats a key held for
        CURSOR_PRESS_SECONDS, and the focus would pass every other row."""
        control = self._menu_control(direction)
        try:
            self.set_input(control, 'pressed', edge=True)
        finally:
            self.set_input(control, 'released', edge=False)

    def _step_focal_focus(self, state, direction, goal):
        """Move Focalized UI's focus one row from `state` and return the state it reaches."""
        before = (state['table']['address'], state['cursor'])
        def moved():
            current = self.menu_graph.current()
            return (current if current is not None
                    and (current['table']['address'], current['cursor']) != before else None)
        for attempt in range(CURSOR_ATTEMPTS):
            self._tap_focal_key(direction)
            try:
                return self.wait_until(moved, 'the focus to move', instruction_limit=CURSOR_MOVE_INSTRUCTIONS)
            except TimeoutError as error:
                if attempt == CURSOR_ATTEMPTS - 1:
                    raise MenuRowUnavailable(f'The focus stopped before {goal}') from error

    def stock_setting_reference(self, name):
        """The stock row that opens a setting (a UI_SETP_* name) by the catalog's checked route."""
        from fujimod.walkthroughs import ref
        from tools.walkthroughs.target import stock_setting_ids

        setting = stock_setting_ids(self.catalog.firmware_id)[name]
        route = self.catalog.data['native_menu']['settings'][str(setting)]
        key, = route['row_keys']
        return ref(menu=self.menu_graph.nodes[route['root_kind']]['node_index'], key=key)

    def change_stock_setting_by_label(self, setting_id, *labels):
        """Resolve one caption in the checked popup and commit its native key."""
        route = self.catalog.data['native_menu']['settings'][str(setting_id)]
        _, table = self.menu_graph.follow_setting_path(
            route['root_kind'], setting_id, route['row_keys'], table_id=route['table_id'])
        choices = [(self.menu_graph.row_label(row), row['value']) for row in table['rows']]
        matching = [key for text, key in choices if text in labels]
        if len(matching) != 1:
            raise ValueError(f'Setting {setting_id} has no unique option labeled {labels!r}: {choices}')
        observed = self.change_stock_setting(setting_id, matching[0], **route, allow_current=True)
        assert observed['option_label'] in labels, observed
        return observed

    def change_stock_setting(self, setting_id, option_key, *, root_kind, row_keys, table_id,
                             allow_current=False, parent_key=None, settle=False, opens_page=False):
        """Preview, confirm, and reopen one setting identified by native numeric keys.

        This intentionally supports only checked stock XPP tables and numeric
        setting/option IDs. It does not resolve labels or dynamic MYMENU rows.
        The setting popup remains open after the committed value is observed.
        `parent_key` names a row of the setting's table that opens a child table holding
        `option_key` (FILM SIMULATION's MONOCHROME and ACROS filter variants): RIGHT opens it,
        and the reopened setting shows the parent row selected.

        `settle` lets the highlighted option's preview finish before OK (on X-T20 2.11 an OK
        pressed as an added film's preview starts is lost). `opens_page` is for an option whose OK opens a page
        of its own (WHITE BALANCE's presets open WB SHIFT), which a second OK confirms unchanged.
        """
        if type(setting_id) is not int or type(option_key) is not int:
            raise ValueError('Stock menu selection requires numeric setting and option IDs')
        if (type(root_kind) is not int or type(table_id) is not int
                or not isinstance(row_keys, (list, tuple))):
            raise ValueError('Stock menu route requires numeric IDs and row keys')
        if self.menu_graph.current() is not None:
            raise ValueError('Stock menu navigation requires a closed menu')
        native_menu = self.catalog.data.get('native_menu')
        settings = native_menu.get('settings') if isinstance(native_menu, Mapping) else None
        route = settings.get(str(setting_id)) if isinstance(settings, Mapping) else None
        route_keys = route.get('row_keys') if isinstance(route, Mapping) else None
        if (not isinstance(route, Mapping) or set(route) != {'root_kind', 'row_keys', 'table_id'}
                or not isinstance(route_keys, (list, tuple))
                or type(route.get('root_kind')) is not int or type(route.get('table_id')) is not int
                or route.get('root_kind') != root_kind
                or tuple(route_keys) != tuple(row_keys)
                or route.get('table_id') != table_id):
            raise ValueError('Setting lacks this explicit checked root, row-key and table route')
        path, target = self.menu_graph.follow_setting_path(
            root_kind, setting_id, row_keys, table_id=table_id)

        state = self._open_menu_root(root_kind)

        route_parent = None
        for key in path:
            row_matches = [row for row in state['table']['rows'] if row['value'] == key]
            if len(row_matches) != 1 or not row_matches[0]['child']:
                raise ValueError('Menu route is not one checked child row')
            row = row_matches[0]
            child = self.menu_graph._table(row['child'])
            self._move_menu_cursor(row['index'])
            route_parent = state['table']['address']
            sequence = self._lcd_sequence()
            self._press_menu_key('right')
            state = self._wait_menu_state(
                lambda current, address=child['address']:
                    current['table']['address'] == address,
                'the checked child menu table', after_sequence=sequence)
        if (target['address'] != state['table']['address'] or target['setting'] != setting_id
                or target['table_id'] != table_id):
            raise ValueError('Menu route did not open the requested numeric setting')

        setting_table, shown_key = target, option_key
        if (self.menu_graph.focal_open()
                and any(row['value'] == option_key for row in state['table']['rows'])):
            # Focalized UI's wheel lists the filter variants beside the films, with no child table.
            parent_key = None
        if parent_key is not None:
            parents = [row for row in state['table']['rows'] if row['value'] == parent_key and row['child']]
            if len(parents) != 1:
                raise ValueError('Setting has no unique child-table row with that native key')
            target = self.menu_graph._table(parents[0]['child'])
            self._move_menu_cursor(parents[0]['index'])
            sequence = self._lcd_sequence()
            self._press_menu_key('right')
            state = self._wait_menu_state(
                lambda current: current['table']['address'] == target['address'],
                'the checked child option table', after_sequence=sequence)
            shown_key = parent_key
        choices = [row for row in state['table']['rows'] if row['value'] == option_key]
        if len(choices) != 1:
            raise ValueError('Setting has no unique option with that native key')
        before = state['selected']['value']
        if before == option_key and not allow_current:
            raise ValueError('Requested option is already selected; no change would be observed')
        sequence = self._lcd_sequence()
        self._move_menu_cursor(choices[0]['index'])
        preview = self.menu_graph.current()
        if preview is None or preview['table']['address'] != target['address'] \
                or preview['selected']['value'] != option_key:
            raise ValueError('Option preview did not reach its checked native key')
        if before != option_key:
            self._wait_menu_state(
                lambda current: current['table']['address'] == target['address']
                and current['selected']['value'] == option_key,
                'the setting option preview', after_sequence=sequence)

        if settle:
            self._run(OPTION_SETTLE_INSTRUCTIONS)
        if opens_page:
            self._press_menu_key('menu_ok')
            self._run(OPTION_SETTLE_INSTRUCTIONS)
        sequence = self._lcd_sequence()
        page_list = self.menu_graph.focal_page_list()
        self._press_menu_key('menu_ok')
        if page_list:
            # A list Focalized UI shows as its own page can stay open after OK; LEFT then goes back.
            committed_key = self.symbols['xpp_focal_page_preview_opening']
            at_parent = lambda: (state := self.menu_graph.current()) and state['table']['address'] == route_parent
            self.wait_until(lambda: self.word(committed_key) == option_key or at_parent(),
                            'the page to keep the chosen key')
            self._run(OPTION_SETTLE_INSTRUCTIONS)
            if not at_parent():
                sequence = self._lcd_sequence()
                self._press_menu_key('left')
        parent = self._wait_menu_state(
            lambda current: current['table']['address'] == route_parent,
            'confirmation back to the parent menu', after_sequence=sequence)
        if parent['selected']['value'] != path[-1]:
            raise ValueError('Parent menu did not retain the selected setting row')
        if self.menu_graph.focal_open():
            # The list still moves out: the row under it opens nothing until it has left.
            self._run(FOCAL_LEAVE_INSTRUCTIONS)
        sequence = self._lcd_sequence()
        self._press_menu_key('right')
        committed = self._wait_menu_state(
            lambda current: current['table']['address'] == setting_table['address']
            and current['selected']['value'] == shown_key,
            'the reopened setting with its committed value', after_sequence=sequence)
        graph = self.menu_graph
        return dict(setting_id=setting_id, path=list(path), previous_option=before,
                    preview_option=option_key, committed_option=committed['selected']['value'],
                    table_id=committed['table']['table_id'], cursor=committed['cursor'],
                    setting_label=graph.row_label(parent['selected']),
                    option_label=committed['selected_label'])

    def _settle_lcd(self, quiet=250_000_000, limit=1_200_000_000):
        """Run until the LCD has published no new frame for `quiet` instructions."""
        start = self.board.instructions
        last = self._lcd_sequence()
        while self.board.instructions - start < limit:
            self._run(STEP * 20)
            if self._lcd_sequence() != last:
                last = self._lcd_sequence()
                start = self.board.instructions
            elif self.board.instructions - start >= quiet:
                return True
        return False

    def _press_until(self, control, predicate, description, *, tries=4,
                     hold=MENU_PRESS_INSTRUCTIONS, limit=400_000_000):
        """Hold one key until the stock screen reaches a state and publishes a newer frame.

        The graph board's key scanner drops a press that arrives while the previous
        screen is still being redrawn, so the LCD is settled and the key repeated.
        """
        for _ in range(tries):
            self._settle_lcd()
            sequence = self._lcd_sequence()
            self._press_menu_key(control, hold)
            def ready():
                frame = self._frames.get(LCD)
                return True if frame is not None and frame[0] > sequence and predicate(
                    self.menu_graph.current()) else None
            try:
                self.wait_until(ready, description, instruction_limit=limit)
                return self.menu_graph.current()
            except TimeoutError:
                continue
        raise ValueError('Stock screen did not reach ' + description)

    def _lcd_pixels(self):
        """Pixels of the newest LCD frame (the drawn screen is the only readout
        for pages whose values the menu graph does not expose)."""
        return bytes(self._frames[LCD][3])

    def change_stock_wb_preset(self, setting_id, option_key, *, root_kind, row_keys, table_id):
        """Confirm one white balance preset, accept its shift screen without a shift, and
        verify both the committed preset and that the shift screen still shows the same pixels.

        The preset popup's MENU/OK keeps the popup (the value changes in place); a second
        MENU/OK opens the stock WB-shift screen (the preset row's child table), and accepting
        that screen closes the menu. The shift values are drawn only, so the drawn frame is
        compared with the one taken for the same preset before it is accepted.
        """
        if type(setting_id) is not int or type(option_key) is not int:
            raise ValueError('Stock menu selection requires numeric setting and option IDs')
        if self.menu_graph.current() is not None:
            raise ValueError('Stock menu navigation requires a closed menu')
        native_menu = self.catalog.data.get('native_menu')
        settings = native_menu.get('settings') if isinstance(native_menu, Mapping) else None
        route = settings.get(str(setting_id)) if isinstance(settings, Mapping) else None
        route_keys = route.get('row_keys') if isinstance(route, Mapping) else None
        if (not isinstance(route, Mapping) or set(route) != {'root_kind', 'row_keys', 'table_id'}
                or not isinstance(route_keys, (list, tuple))
                or type(route.get('root_kind')) is not int or type(route.get('table_id')) is not int
                or route.get('root_kind') != root_kind
                or tuple(route_keys) != tuple(row_keys)
                or route.get('table_id') != table_id):
            raise ValueError('Setting lacks this explicit checked root, row-key and table route')
        path, target = self.menu_graph.follow_setting_path(
            root_kind, setting_id, row_keys, table_id=table_id)

        def open_path():
            state = self._open_menu_root(root_kind)
            for key in path:
                rows = [row for row in state['table']['rows'] if row['value'] == key]
                if len(rows) != 1 or not rows[0]['child']:
                    raise ValueError('Menu route is not one checked child row')
                child = self.menu_graph._table(rows[0]['child'])
                self._move_menu_cursor(rows[0]['index'])
                sequence = self._lcd_sequence()
                self._press_menu_key('right')
                state = self._wait_menu_state(
                    lambda current, address=child['address']:
                        current['table']['address'] == address,
                    'the checked child menu table', after_sequence=sequence)
            if target['address'] != state['table']['address']:
                raise ValueError('Menu route did not open the requested numeric setting')
            return state

        def preset_child(popup):
            return self.menu_graph._table(
                [row for row in popup['table']['rows'] if row['value'] == option_key][0]['child'])

        state = open_path()
        choices = [row for row in state['table']['rows'] if row['value'] == option_key]
        if len(choices) != 1:
            raise ValueError('Setting has no unique option with that native key')
        before = state['selected']['value']
        if before == option_key:
            raise ValueError('Requested option is already selected; no change would be observed')
        tuning_address = preset_child(state)['address']
        self._move_menu_cursor(choices[0]['index'])
        self._settle_lcd()
        # The first MENU/OK commits the highlighted preset (the popup keeps its place and
        # repaints); the next one opens the preset row's child, the stock WB-shift screen.
        tuning = self._press_until(
            'menu_ok', lambda current: current is not None
            and current['table']['address'] == tuning_address,
            'the stock white balance shift screen after confirming the preset')
        reference = self._lcd_pixels()
        self._press_until('back', lambda current: current is not None
                          and current['table']['address'] == target['address'],
                          'the white balance preset popup after its shift screen')
        shift = self._press_until(
            'menu_ok', lambda current: current is not None
            and current['table']['address'] == tuning['table']['address'],
            'the white balance shift screen of the confirmed preset')
        pixels = self._lcd_pixels()
        if self._press_until('menu_ok', lambda current: current is None,
                             'the closed stock menu after accepting the shift screen') is not None:
            raise ValueError('White balance shift screen did not close the menu')
        reopened = open_path()
        committed = reopened['selected']['value']
        if committed != option_key:
            raise ValueError('White balance preset did not commit')
        if pixels != reference or shift['cursor'] != tuning['cursor']:
            raise ValueError('White balance shift screen changed before it was accepted')
        return dict(setting_id=setting_id, path=list(path), previous_option=before,
                    preview_option=option_key, committed_option=committed,
                    table_id=reopened['table']['table_id'], cursor=reopened['cursor'],
                    setting_label=self.menu_graph.row_label(reopened['selected']),
                    option_label=reopened['selected_label'],
                    shift_screen=dict(table_id=shift['table']['table_id'],
                                      setting=shift['table']['setting'],
                                      cursor=shift['cursor']),
                    shift_unchanged=pixels == reference)

    # Physical controls through the stock scanner

    def physical_controls(self):
        """The body catalog's physical controls."""
        return self.inputs.controls

    def control_positions(self, control_id):
        """The body catalog's positions of a positional control, in order."""
        return [dict(id=item['id'], label=item.get('label') or item['id'])
                for item in self.inputs.controls[control_id]['positions']]

    def control_position(self, control_id):
        """The declared position the control is at now: its ADC band, or the focus selector's
        lines. A sprung lever rests between its positions."""
        if control_id == 'focus_mode_selector':
            return self.FOCUS_POSITIONS[self._focus]
        if self._sprung_lever(control_id):
            return None
        return self.inputs.position(control_id)

    def _sprung_lever(self, control_id):
        behavior = self.inputs.controls[control_id]['behavior']
        return behavior.get('kind') == 'lever' and behavior.get('momentary') is True

    @staticmethod
    def _declared_control_positions(control):
        behavior = control.get('behavior') if isinstance(control, Mapping) else None
        if not isinstance(behavior, Mapping):
            return None
        kind = behavior.get('kind')
        if kind == 'dial':
            motion = behavior.get('motion')
            if not isinstance(motion, Mapping) or motion.get('kind') != 'positions':
                return None
            rows = motion.get('positions')
        elif kind in ('lever', 'switch'):
            rows = behavior.get('positions')
        else:
            return None
        if not isinstance(rows, list):
            return None
        positions = [row['id'] for row in rows if isinstance(row, Mapping)
                     and row.get('asserted') is True and isinstance(row.get('id'), str)]
        return positions or None

    def set_control_position(self, control_id, position, result):
        """Move a declared positioned control and wait for its stock result.

        Dials and latching levers use the declared ADC positions; the focus selector uses
        its declared GPIO lines. Unknown or non-positional controls are refused."""
        if not isinstance(control_id, str) or not control_id:
            raise ValueError('Control ID must be nonempty text')
        controls = getattr(self.inputs, 'controls', None)
        control = controls.get(control_id) if isinstance(controls, Mapping) else None
        if not isinstance(control, Mapping):
            raise ValueError('Unknown physical control: ' + control_id)
        positions = self._declared_control_positions(control)
        if positions is None:
            raise ValueError(f'Control {control_id} has no declared positions')
        if not isinstance(position, str) or position not in positions:
            raise ValueError(f'Control {control_id} has no declared position {position!r}')
        if control_id == 'focus_mode_selector':
            mode = next((mode for mode, declared in self.FOCUS_POSITIONS.items()
                         if declared == position), None)
            if mode is None:
                raise ValueError(f'Focus selector has no mode for position {position!r}')
            index = None
            if self.guide is not None:
                index = self.guide.input(self._presentation(control_id), True, self._seconds())
                self.input_index = index
            try:
                self.set_focus_mode(mode)
                self.wait_until(result, f'{control_id} {position} result')
            finally:
                if self.guide is not None:
                    self.guide.input(self._presentation(control_id), False, self._seconds())
            return
        if self.control_position(control_id) == position:
            self.wait_until(result, f'{control_id} {position} result')
            return
        self.set_input(control_id, 'position', position=position, edge=True)
        try:
            self.wait_until(result, f'{control_id} {position} result')
        finally:
            if self.guide is not None:
                self.guide.input(self._presentation(control_id), False, self._seconds())

    @staticmethod
    def _presentation(control_id, steps=None):
        """Record catalog identities, including the direction of a dial turn."""
        if steps:
            return control_id + ('.increase' if steps > 0 else '.decrease')
        return control_id

    def set_input(self, control_id, state, *, edge=None, position=None, steps=None, seconds=3):
        """Apply one input and return once the stock key-event entry has received it.

        ``pressed`` holds a button, ``released`` lets it go and ``position`` moves a dial or
        lever. Acceptance is the firmware's own call of the located key-event entry with the
        input's scanner physical key and pressed state; the entry is only observed. ``edge``
        True records a press and sets ``input_index``; False records a release."""
        if state == 'turn':
            return self._turn_input(control_id, steps, edge, position, seconds)
        if state not in ('pressed', 'released', 'position'):
            raise ValueError('Unsupported input state: ' + str(state))
        if (state == 'position') != (position is not None) or steps is not None:
            raise ValueError('Only a position input takes a position')
        if edge is not None and self.guide is not None:
            index = self.guide.input(self._presentation(control_id), edge, self._seconds())
            if edge:
                self.input_index = index
        applied = self.board.virtual_ticks
        if state == 'pressed':
            self._accepted(lambda: self.inputs.press(control_id), 1, control_id, seconds)
        elif state == 'released':
            self._accepted(self.inputs.release, 0, control_id, seconds)
        elif control_id == 'focus_mode_selector':
            self.set_focus_mode(next(mode for mode, declared in self.FOCUS_POSITIONS.items()
                                     if declared == position))
        elif self._sprung_lever(control_id):
            # Thrown to one side it closes that contact; let go, it springs back.
            self._accepted(lambda: self.inputs.press(control_id, position), 1,
                           f'{control_id} at {position}', seconds)
            self._accepted(self.inputs.release, 0, control_id, seconds)
        else:
            self._accepted(lambda: self.inputs.set_position(control_id, position), 1,
                           f'{control_id} at {position}', seconds)
        return applied

    def _turn_input(self, control_id, steps, edge, position, seconds):
        """Turn an endless dial and return once the firmware's decoder has sent every step's event.

        The catalog's `dial_event` is the decoder's send of one decoded step, with the event in
        r0; it is only observed."""
        if type(steps) is not int or steps == 0 or position is not None:
            raise ValueError('A dial turn takes a nonzero step count and no position')
        row = self.inputs.dial_row(control_id, steps)
        if row is None or 'dial_event' not in self.catalog.data['observation']:
            raise ValueError('Dial turns have no located key-event acceptance on this body')
        if edge is not None and self.guide is not None:
            index = self.guide.input(self._presentation(control_id, steps), edge, self._seconds())
            if edge:
                self.input_index = index
        applied = self.board.virtual_ticks
        self._observed('dial_event', lambda: self.inputs.turn_dial(control_id, steps),
                       lambda queued, seen: seen.count((row['event'],)) >= abs(steps), KEY_EVENT_ARGUMENTS[:1],
                       f"{control_id} turned {steps} (event {row['event']})", seconds)
        return applied

    def _accepted(self, apply, pressed, description, seconds):
        """Apply an input, then observe the key-event entry until it receives the input's
        scanner physical key with ``pressed``."""
        return self._observed('key_event', lambda: apply()['physical_key'],
                              lambda key, seen: (key, pressed) in seen, KEY_EVENT_ARGUMENTS,
                              f'{description} (state {pressed})', seconds)

    def _observed(self, name, apply, accepted, registers, description, seconds):
        """Apply an input, then watch the located ``name`` instruction until ``accepted``."""
        located = self.catalog.data['observation'].get(name)
        if not isinstance(located, Mapping) or type(located.get('address')) is not int:
            raise ValueError(f'{self.catalog.data["body_id"]}: no located key-event entry')
        native, address = self.board.native, located['address']
        seen = []
        # A guide that watches entries keeps them while an input is observed.
        watched = self._entries
        if watched is not None:
            self._entries = {**watched, address: lambda core: seen.append(
                tuple(native.reg_read(core, r) for r in registers))}
        for core in (0, 1):
            native.instruction_points(core, sorted({address, *(watched or ())}))
        try:
            applied = apply()
            deadline = self.board.virtual_ticks + round(seconds * self.ticks_per_second)
            while not accepted(applied, seen):
                if self.board.virtual_ticks >= deadline:
                    raise TimeoutError(f'The stock scanner did not accept {description}, '
                                       f'input {applied}; events: {seen}')
                self._run(STEP)
                while (event := native.instruction_event()) is not None:
                    core, pc = event
                    seen.append(tuple(native.reg_read(core, r) for r in registers))
                    native.instruction_resume(core, pc)
        finally:
            self._entries = watched
            for core in (0, 1):
                native.instruction_points(core, sorted(watched or ()))
        return seen

    def tap_physical(self, identifier, *, navigation=False, screens=None):
        """Press and release one body button, as the other cameras do.

        A button on its own GPIO line (``GPIO_BUTTONS``) is held on that line; any other
        catalog button goes through the stock ADC scanner and waits for the key-event
        entry to accept each edge. Frames are taken on every run step, so ``screens``
        selects nothing here."""
        del screens
        with self.guide.action(navigation=navigation):
            if GPIO_BUTTONS.get(identifier) in self._lines:
                self._press_button(identifier)
            else:
                self.set_input(identifier, 'pressed', edge=True)
                self.set_input(identifier, 'released', edge=False)

    def return_to_shooting(self):
        """Leave a stock menu or playback, then wait for the live view.

        The mode reads REC for up to two seconds before stock has drawn the live view again; a
        DISP/BACK press in between is lost.

        Playback is left with a shutter half press, as on every body: PLAY in playback switches
        the shown SD slot on a two-slot body (X-T2: "2 NO CARD") instead of returning to REC."""
        if self.menu_graph.current() is not None:
            self.close_stock_menu()
        if self.mode() == self.catalog.modes['play']:
            self.half_press_shutter()
        self.wait_until(self._live_view_drawn, 'the REC screen', seconds=5)

    def _live_view_drawn(self):
        drawn = self.stock_screens.read(self.board, 'page')
        shown = self.render_probe()['current_page']
        if shown is not None:
            shown = self.stock_screens.screen_id(shown, 'page')
        return (self.mode() == self.catalog.modes['record'] and drawn in self.stock_screens.shooting_screens
                and shown in (None, drawn))

    def display_level(self):
        """The shooting display level the stock UI drew on the LCD."""
        return self.stock_screens.display_level(self.board)

    def display_levels(self):
        """The shooting display levels this body's stock screens locate, in DISP/BACK order."""
        return self.stock_screens.display_levels()

    def set_display_level(self, level):
        """Drive DISP/BACK until the requested stock shooting screen is drawn."""
        wanted = self.stock_screens.shooting_display(level)
        if self.mode() != self.catalog.modes['record'] or self.menu_active():
            raise RuntimeError('Display level requires shooting view with the menu closed')
        for _ in range(8):
            drawn = self.stock_screens.read(self.board, 'page')
            if drawn == wanted:
                self.guide.report.setdefault('display_levels', []).append(dict(
                    level=level, native_mode=drawn))
                return
            with self.guide.action(navigation=True, capture=False):
                self._press_menu_key('back')
            self.wait_until(lambda: self.stock_screens.read(self.board, 'page') != drawn,
                            'the next stock shooting display level', seconds=3)
        raise AssertionError(f'DISP/BACK did not select native display level {level}')

    def close_stock_menu(self):
        """Leave the stock menu with DISP/BACK until it is closed."""
        for _ in range(8):
            if self.menu_graph.current() is None:
                return
            self._press_menu_key('back')
            self._run(30_000_000)
        raise ValueError('Stock menu did not close')

    def card_file(self, path):
        from tools.emulator.prepare.card import CardFiles
        return CardFiles.for_board(self.board).read(path)

    def imaging_frames(self):
        """Register-bus frames the imaging control logged (needs imaging_write_log=True):
        dicts with sequence, cpu, pc, tick, select, write, register and value."""
        states = json.loads(self.board.native.device_states('xpp-imaging-control'))
        if len(states) != 1:
            raise RuntimeError('Expected one X-Processor Pro imaging control')
        return list(states[0].get('write_log') or ())

    def _photos(self):
        from tools.walkthroughs.photos import saved_photos
        return saved_photos(self.board, store=self.photo_store)

    def take_photo(self, *, expected_count=1, hold_seconds=None):
        """A full press (S1, then S2) to a new JPEG on the card, then REC live view again."""
        if expected_count != 1 or hold_seconds is not None:
            raise ValueError('Walkthroughs take single frames only')
        photo, = self._take_still({'.JPG'})
        return dict(photo, photos=[photo])

    def take_raw_photo(self, *, with_jpeg=True):
        """Select FINE+RAW or RAW in I.Q., then return the guest-written files."""
        self.return_to_shooting()
        setting = self.menu_graph.setting_names['UI_SETP_QUALITY']
        route = self.catalog.data['native_menu']['settings'][str(setting)]
        quality = self.change_stock_setting(setting, 2 if with_jpeg else 4,
                                            **route, allow_current=True)
        self.close_stock_menu()
        photos = self._take_still({'.JPG', '.RAF'} if with_jpeg else {'.RAF'})
        raw = next(photo for photo in photos if photo['path'].endswith('.RAF'))
        jpeg = next((photo for photo in photos if photo['path'].endswith('.JPG')), None)
        return dict(raw, photos=photos, jpeg=jpeg, quality=quality)

    def develop_raw_photo(self, raw=None, *, film_key=None):
        """Develop a RAW in PLAY, taking a new FINE+RAW shot if no source was supplied."""
        from .playback_raw import develop

        if raw is None:
            raw = self.take_raw_photo()
        return develop(self, raw, film_key)

    def _take_still(self, extensions):
        from tools.walkthroughs.photos import PhotoInventory
        from tools.emulator.prepare.card import CardBusy, CardUnavailable, InvalidFile
        inventory = PhotoInventory(self.board, self.photo_store, include_paired_raw='.RAF' in extensions)
        record = self.catalog.modes['record']
        before = None
        def baseline():
            nonlocal before
            try:
                before = set(inventory.poll(strict=True))
            except (CardBusy, CardUnavailable, InvalidFile):
                return False
            return self.mode() == record
        self.wait_until(baseline, 'REC with a complete card inventory', seconds=15)
        observation = self.catalog.data['observation']
        # New marker codes, kept across the log's restart when REC resumes after the save.
        new, last = [], len(self.markers())
        def collect():
            nonlocal last
            log = self.markers()
            new.extend(log if len(log) < last else log[last:])
            last = len(log)
        photos = {}
        def saved():
            nonlocal photos
            collect()
            photos = {path: value for path, value in inventory.poll().items() if path not in before}
            stems = {path[:-4] for path in photos}
            saved_extensions = {path[-4:] for path in photos}
            if len(stems) > 1 or not saved_extensions <= extensions:
                raise RuntimeError(f'One full press saved unexpected files: {sorted(photos)}')
            return saved_extensions == extensions
        with self.guide.action():
            index = self.guide.input('shutter_button', True, self._seconds())
            self._gpio(self._lines['shutter_half'], False)
            self._run(20 * STEP)
            self._gpio(self._lines['shutter_full'], False)
            try:
                self.wait_until(saved, 'new ' + ' and '.join(sorted(extensions)) + ' files on the SD card',
                                seconds=15)
            finally:
                self._gpio(self._lines['shutter_full'], True)
                self._gpio(self._lines['shutter_half'], True)
                self.guide.input('shutter_button', False, self._seconds())
            # Live view resumes: the live-view frame marker recurs after the save.
            shot = len(new)
            def live_view():
                collect()
                return self.mode() == record and observation['live_view_marker'] in new[shot:]
            self.wait_until(live_view, 'REC live view after the save', seconds=15)
            self._check_shutter()
        missing = [code for code in observation['shot_markers'] if code not in new]
        if missing:
            raise RuntimeError('The full press saved a photo without the shot steps ' +
                               ', '.join(f'{code:#010x}' for code in missing))
        files = list(photos.values())
        self.guide.report.setdefault('photos', []).append(dict(
            input_index=index, instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks,
            files=files, markers=[f'{code:08x}' for code in observation['shot_markers']]))
        self._last_photo = files[0]
        return files

    def _decoder(self):
        state = json.loads(self.board.native.device_states('xpp-jpeg-decoder'))
        if len(state) != 1:
            raise RuntimeError('Expected one JPEG decoder on the graph')
        return state[0]

    def _step_playback(self):
        """Step PLAY one frame back with a cursor-length LEFT. A menu-length hold (30M) lets the
        stock key autorepeat run: on the X-T2, frames with an Exif date released it between
        the first step's request and the repeat that completes it, and PLAY stayed on the
        shown frame."""
        with self.guide.action(navigation=True):
            self._press_control(self._menu_control('left'), CURSOR_PRESS_INSTRUCTIONS,
                                CURSOR_RELEASE_INSTRUCTIONS, hold_seconds=CURSOR_PRESS_SECONDS)

    def enter_playback(self, photo):
        """Enter PLAY and observe the decoder consuming this JPEG or the RAF's preview.

        PLAY opens the newest or the previously viewed frame, and a camera already in PLAY
        (after RAW CONVERSION) shows the frame it converted from, so the native DCF ring is
        stepped with LEFT, each frame's decode proven before the next press, until the
        decoder consumes the requested file. File order is not inferred from names."""
        photos = self._photos()
        if photo['path'].upper() not in {path.upper() for path in photos}:
            raise ValueError('Requested photograph is not on the card')
        payload = self.photo_store.get(photo['path']).payload
        prefixes = {0}
        if photo['path'].endswith('.RAF'):
            preview = next(entry for entry in photo['previews'] if entry['kind'] == 'raf-preview')
            offset = preview['offset']
            payload = payload[offset:offset + preview['bytes']]
            # Stock can place the RAF preview at its offset within a DMA burst.
            prefixes.add(offset % 64)
        play = self.catalog.modes['play']
        decoded = {}

        def requested(state):
            words = {int(key): value for key, value in state['words'].items()}
            prefix = words.get(0x110, 0) - len(payload)
            if state['status'] != 0 or prefix not in prefixes:
                return False
            stream = bytes(self.board.read_memory(words[0x10c] + prefix, len(payload), 0))
            if stream != payload:
                return False
            from PIL import Image
            with Image.open(BytesIO(stream)) as image:
                decoded.update(stream=hex(words[0x10c]), stream_bytes=words[0x110], runs=state['runs'],
                               dimensions=image.size)
            return True

        runs = self._decoder()['runs']
        if self.mode() != play:
            with self.guide.action():
                self._press_button('playback_button')
        elif runs and requested(self._decoder()):
            runs = None
        else:
            self._step_playback()
        frames = len({path[:-4].upper() for path in photos})
        for _ in range(frames if runs is not None else 0):
            matched = []
            def advanced():
                state = self._decoder()
                if self.mode() != play or state['runs'] <= runs or state['status'] != 0:
                    return False
                matched.append(requested(state))
                return True
            self.wait_until(advanced, 'stock playback decoding the card photograph', seconds=15)
            if matched[-1]:
                break
            # A frame can decode in more than one run; the press waits for the display to settle.
            self._settle_lcd(quiet=20_000_000)
            if requested(self._decoder()):
                break
            runs = self._decoder()['runs']
            self._step_playback()
        else:
            if runs is not None:
                raise RuntimeError('Native playback did not reach ' + photo['path'])
        shown = dict(path=photo['path'], dimensions=tuple(decoded['dimensions']), decoder=decoded)
        self.guide.report.setdefault('playback', []).append(dict(shown, dimensions=list(shown['dimensions']),
            instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks))
        return shown

    def show_photo_information_off(self, tries=4):
        """DISP/BACK to the stock playback information-off page, still showing the captured JPEG.

        That page is the photo alone: the firmware clears display-output +0x000 bit 2 (the OSD
        layer group) and leaves the video layer programmed, so the published frame is the image
        plane. The base screen byte stays PLAYSTART on this page, so the drawn sub-screen byte
        identifies it. The key scanner drops a press while the previous screen is still drawn,
        so the LCD settles before each press. The frame is read once the firmware has committed
        the OSD group off and the LCD has published a newer frame; its non-black fraction is
        reported so a test can require the picture instead of a cleared screen.
        """
        photo = getattr(self, '_last_photo', None)
        if photo is None or self.mode() != self.catalog.modes['play']:
            raise RuntimeError('The information-off page requires a captured photo in playback')
        playback = self.catalog.data['observation']['playback']
        off, drawn_off = int(playback['info_off_screen']), int(playback['info_off_drawn'])
        pressed = None
        for _ in range(tries):
            if self.stock_screens.read(self.board, 'page') == drawn_off:
                break
            self._settle_lcd(quiet=20_000_000)
            drawn = self.stock_screens.read(self.board, 'page')
            pressed = self._lcd_sequence()
            self._press_menu_key('back')
            try:
                self.wait_until(lambda drawn=drawn: self.stock_screens.read(self.board, 'page') != drawn,
                                'the next stock playback page', seconds=1)
            except TimeoutError:
                continue
        if self.stock_screens.read(self.board, 'page') != drawn_off or self.stock_screens.read(self.board) != off:
            raise RuntimeError('DISP/BACK did not reach the stock information-off page')
        self.wait_until(lambda: not self._osd_group_on(),
                        'the information-off page to clear the OSD layer group', seconds=5)
        # The LCD publishes only changed frames; the page's frame follows the commit within
        # one scanout and may land in the same run step that observed the commit.
        committed = self.board.virtual_ticks
        self.wait_until(lambda: self._frames[LCD][4] >= committed and (pressed is None or self._frames[LCD][0] > pressed),
                        'an LCD frame of the information-off page', seconds=5)
        sequence, width, height, rgba, tick = self._frames[LCD]
        pixels = width * height
        visible = sum(1 for index in range(0, len(rgba), 4)
                      if max(rgba[index:index + 3]) > 8)
        shown = dict(path=photo['path'], page=self.stock_screens.read(self.board),
                     drawn=self.stock_screens.read(self.board, 'page'), osd_group=self._osd_group_on(),
                     frame_sequence=sequence, frame_tick=tick, width=width, height=height,
                     visible_pixels=visible, pixels=pixels,
                     visible_fraction=visible / pixels, photo_visible=visible * 2 > pixels,
                     instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks)
        if self.guide is not None:
            self.guide.report.setdefault('photo_information_off', []).append(shown)
        return shown

    def show_photo_information(self):
        """DISP/BACK until the stock PLAYINFO page, still showing the captured JPEG."""
        photo = getattr(self, '_last_photo', None)
        if photo is None or self.mode() != self.catalog.modes['play']:
            raise RuntimeError('Photo information requires a captured photo in playback')
        info = {value: name for name, value in
                self.catalog.data['observation']['playback']['info_screens'].items()}
        # The base screen stays PLAYSTART on the information-off page; the drawn sub-screen
        # changes on every DISP/BACK step.
        seen = set()
        while (page := self.stock_screens.read(self.board)) not in info:
            drawn = self.stock_screens.read(self.board, 'page')
            if drawn in seen:
                raise RuntimeError('DISP/BACK did not reach the stock photo-information page')
            seen.add(drawn)
            self._press_menu_key('back')
            self.wait_until(lambda: self.stock_screens.read(self.board, 'page') != drawn,
                            'the next stock playback page', seconds=15)
        state = self._decoder()
        words = {int(key): value for key, value in state['words'].items()}
        stream = bytes(self.board.read_memory(words[0x10c], words[0x110], 0))
        if self.mode() != self.catalog.modes['play'] or stream != self.card_file(photo['path']):
            raise RuntimeError('Photo information does not show the captured JPEG')
        from PIL import Image
        with Image.open(BytesIO(stream)) as image:
            dimensions = image.size
        shown = dict(path=photo['path'], dimensions=list(dimensions), info_display=True,
                     info_page=page, info_screen=info[page],
                     instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks)
        if self.guide is not None:
            self.guide.report.setdefault('photo_information', []).append(shown)
        return dict(shown, dimensions=tuple(dimensions))
