"""X-T3 5.11 walkthrough adapter: a FujiMod SD card image on the strict XP4 board.

The board is the checked `xt3-511` boot graph (strict, no discovery): an access to an
undeclared device fails the run. A flash-loader card starts at the boot ROM reset vector
(`tools.emulator.prepare.xp4_rom_start`): the ROM reads the card's ffinit.bin and ffboot.bin
from the emulated SD card, and the stock loader then runs from the NOR model. Any other card
starts the way the camera's loader leaves it (`tools.sd_boot.emulate_sd_card`'s route start:
the expanded ffboot.bin in RAM, the loader handoff block restored, every core at the
loader's return), so the boot ROM card read is not executed. Inputs are physical: the ADC ladder levels the camera reads
for its buttons and the detent levels of its position dials (walkthrough.json `inputs.adc`), and the GPIO pad levels
of its switches (`inputs.switches`). Screenshots are the frames the LCD
controller scans out of what the firmware programmed. State checks only read RAM.

The XP4 board has no keyframe (`Board.checkpoint()` refuses it), so a booted camera is
reused by forking its process (`tools.walkthroughs.parallel`).
"""
from contextlib import contextmanager
from pathlib import Path
import json
import os
import struct

from emulator.viewer.adc_ladder import AdcLadder
from emulator.viewer.camera import Camera
from emulator.viewer.xp4_inputs import CATALOG_KIND, CommandDials, GpioPads, GpioSwitches, catalog_pads
from emulator.viewer.xt3_511 import tree_nav
from emulator.viewer.xt3_511.position_controls import PositionControls
from emulator.viewer.xt3_511.touch_map import panel_point

COHERENT_RANGES = Path(__file__).with_name('coherent_ranges.json')
MOVIE_RECORDING = Path(__file__).with_name('movie_recording.json')
CAMERA_SETTINGS = {'setup': 'done', 'language': 'en'}


def movie_bench(declared):
    """Split `movie_recording.json` into the bench's own boot settings (`camera_settings`, added to
    CAMERA_SETTINGS only with the bench) and the board's movie declaration (the rest)."""
    settings = declared.get('camera_settings', {})
    if not isinstance(settings, dict) or not all(type(k) is str and type(v) is str for k, v in settings.items()):
        raise ValueError('Movie recording camera settings are named string values')
    board = {key: ({k: v for k, v in value.items() if k != 'camera_settings'} if key == 'basis' else value)
             for key, value in declared.items() if key != 'camera_settings'}
    return dict(settings), board


def execution_clock(profile, *, required):
    """The graph's declared instructions-per-tick ratio; None when it declares none."""
    declared = profile.board.get('execution_clock')
    if declared is None:
        if required:
            raise ValueError('An SD card image start requires the declared execution clock')
        return None
    return tuple(declared['instructions_per_tick'])


def with_default_look(defaults, card_files):
    """`card_files` with each section of the default settings its own settings file leaves out: a run's own settings
    (quick mode turns the animations off) and a guide's keep the look the shared menu helpers drive."""
    result = dict(card_files)
    for name in defaults.keys() & card_files.keys():
        settings = {**json.loads(defaults[name]), **json.loads(card_files[name])}
        result[name] = json.dumps(settings, separators=(',', ':')).encode()
    return result


class XT3Camera(PositionControls, Camera):
    """Strict XP4 graph-board execution of a FujiMod SD card image or a stock inventory."""

    BODY = 'X-T3'
    LIMITS = ('Strict XP4 graph-board execution of {start}; screenshots are the LCD frames the '
              'display controller scanned out of what the firmware programmed. Screen completion is a quiet '
              'interval without a new scanned-out frame, not a decoded stock render-completion proof. '
              'Emulator execution is not a physical-camera observation.')
    STARTS = {'image': 'the FujiMod SD card image',
              'stock': 'the stock firmware image from the checked boot graph'}
    # Whether the firmware ships a mod target (decomp/mods/targets/<id>.json) with its stock symbols.
    TARGET_DOCUMENT = True
    # Board-profile selections this adapter models beside the catalog graph.
    BOARD_PROFILES = ()
    # Whether an SD card image start needs the body's declared execution clock (the X-T3 boots only at 6:1).
    IMAGE_CLOCK_REQUIRED = True
    # An image's SD card files a guide that declares none of its own starts with. The menu opens in the X100VI
    # look on a body whose stock menus are a menu tree (FOCALIZED_XT3_STYLE_DEFAULT); the shared menu helpers
    # (focal_nav) drive the STOCK look. A guide of the X100VI look, or of the default, declares its settings. A file
    # the image's own SD card holds stays.
    CARD_FILES = {'FUJIMOD/SETTINGS.JSN': b'{"menu":{"style":"stock"}}'}
    # The shared guides' names of keys an X-Processor 4 catalog binds under its own.
    SHARED_KEYS = {'menu': 'menu_ok', 'ok': 'menu_ok', 'q': 'quick'}
    # Resolved input groups a body may declare; each stays None when it declares none.
    gpio = None
    dials = None
    switches = None
    menu_coverage = None
    # The ARM engine of a ROM-start board. Ledger B-xp4-rom-thumb-dynarmic: Unicorn, until a body is qualified on
    # Dynarmic from the ROM. Boards that do not start from the ROM keep FujiMod's XP4 default, Dynarmic.
    ROM_START_CPU_BACKEND = 'unicorn'
    # Megabytes of translated code per core on Dynarmic (8 to 128); None keeps FujiMod's default.
    TRANSLATED_CODE_MEGABYTES = None
    # The declared execution clock, instructions per ticks; a graph without one runs at the board's 1:1 default.
    _clock = (1, 1)
    # A held input is re-checked against the guest clock this often.
    HOLD_STEP_INSTRUCTIONS = 1_000_000

    @classmethod
    def check_options(cls, board_profile, settings_capture):
        """Refuse the board selections this adapter does not model, before a board is built."""
        if board_profile not in (None, *cls.BOARD_PROFILES) or settings_capture is not None:
            raise ValueError(f'{cls.BODY} walkthroughs run the SD card image with the catalog graph only; '
                             'board profiles and settings captures are not modeled')
        return board_profile

    def __init__(self, inventory, output, *, catalog, card_files=None, board_profile=None,
                 settings_capture=None, coherent=None, movie=None, movie_path=None,
                 settings_watch_reference=None, settings_watch_mode=None):
        """`inventory` is the run's `CardBuild` (SD card image and its xp4_mods build) or `StockInventory`. `coherent` models the data
        cache over the display pixmaps (`coherent_ranges.json`); the default follows XT3_COHERENT_CACHE=1. `movie` adds
        the declared movie recording devices (`movie_recording.json`); the default follows XT3_MOVIE_RECORDING=1.
        `movie_path` selects that declaration; the default is this body's file."""
        self.check_options(board_profile, settings_capture)
        # What a cold start with the card's files builds the next board from (`restart_with_sd_card`).
        self._board_options = dict(board_profile=board_profile, settings_capture=settings_capture, coherent=coherent,
                                   movie=movie, movie_path=movie_path,
                                   settings_watch_reference=settings_watch_reference,
                                   settings_watch_mode=settings_watch_mode)
        from tools.emulator.prepare.armv7a import RustApplicationBoard
        from tools.sd_boot.emulate_sd_card import emulate_sd_card
        from tools.walkthroughs.fixtures import checked_files, file_identity
        defaults = {} if inventory.manifest['mode'] != 'image' else {
            name: data for name, data in self.CARD_FILES.items() if not (Path(inventory.card) / name).is_file()}
        card_files = checked_files({**defaults, **with_default_look(defaults, card_files or {})})
        self.catalog, self.inventory, self.output = catalog, inventory, Path(output)
        data = catalog.data
        mode = inventory.manifest['mode']
        if mode not in self.STARTS:
            raise ValueError(f'{self.BODY} walkthroughs run an image or stock inventory')
        # `card` is the run's `CardBuild` (SD card image + xp4_mods build); a stock
        # inventory has neither, so the checked graph boots the registered update.
        self.card, self.start = (inventory if mode == 'image' else None), self.STARTS[mode]
        # A body whose button ladder is not located declares no `inputs.adc`:
        # the run boots with no physical button input and every press refuses.
        # `inputs.gpio` and `inputs.dials` are separate resolved declarations:
        # the scanner's direct pads and the endless countdown-timer dials.
        self._adc = data['inputs'].get('adc')
        profile = catalog.profile
        self._gpio = data['inputs'].get('gpio')
        if self._gpio is not None and self._gpio.get('kind') == CATALOG_KIND:
            # A control with an ADC ladder level is driven there; every other bound key is a GPIO pad.
            ladder = AdcLadder(self._adc).keys() if self._adc is not None else set()
            keys = [key for key in data['inputs']['bindings'].values() if key not in ladder]
            self._gpio = catalog_pads(catalog.firmware_id, keys, profile.board['gpio_input']['levels'])
        self.gpio = GpioPads(self._gpio) if self._gpio is not None else None
        # Positional switches read as GPIO pad groups; None when the body declares none.
        switches = data['inputs'].get('switches')
        self.switches = GpioSwitches(switches) if switches is not None else None
        self._execution = data['execution']
        self._observation = data['observation']
        self._unsupported = data['inputs']['unsupported']
        # A body whose touch panel is not decoded declares no `inputs.touch`; touch input then refuses.
        self._touch = data['inputs'].get('touch')
        self.symbols = dict(inventory.symbols)
        self.target = (json.loads((catalog.root / 'decomp/mods/targets' / f'{catalog.firmware_id}.json').read_text())
                       if self.TARGET_DOCUMENT else None)
        dial_input = data['inputs'].get('dials')
        if dial_input is None and (countdown := profile.board.get('countdown_dials')) is not None:
            dial_input = {'command_dials': {'mechanism': 'countdown_timer_quadrature', 'dials': countdown['dials']}}
        self.dials = CommandDials(dial_input) if dial_input is not None else None
        clock = execution_clock(profile, required=self.card is not None and self.IMAGE_CLOCK_REQUIRED)
        if clock is not None:
            self._clock = clock
        rom_start = self.starts_from_rom(inventory)
        if rom_start:
            board_start, rom_limits = self.rom_start(catalog, dict(card_files))
        else:
            board_start = dict(card_files=card_files)
        countdown_dials = self.dials.countdown_declaration() if self.dials is not None else None
        if coherent is None:
            coherent = os.environ.get('XT3_COHERENT_CACHE') == '1'
        if coherent:
            declared = json.loads(COHERENT_RANGES.read_text())
            board_start['coherent_ranges'] = dict(line_bytes=declared['line_bytes'], ranges=sorted(
                {(int(r['begin'], 16), int(r['begin'], 16) + r['size']) for r in declared['ranges']}))
        if movie is None:
            movie = os.environ.get('XT3_MOVIE_RECORDING') == '1'
        declaration = MOVIE_RECORDING if movie_path is None else Path(movie_path)
        self.movie_recording = json.loads(declaration.read_text()) if movie else None
        camera_settings = dict(CAMERA_SETTINGS)
        if self.movie_recording is not None:
            settings, board_start['movie_recording'] = movie_bench(self.movie_recording)
            camera_settings.update(settings)
        # Ledger B-xp4-rom-thumb-dynarmic: about 9 of 14 X-T4 stock record-picture runs from the ROM aborted in
        # Dynarmic::IR::Block::SetTerminal (`!HasTerminal()`, 2026-12-12). FujiMod has fixed that abort since
        # (openfugaku/dynarmic#8, openfugaku-tools#1865); a body names Dynarmic here once its own runs are checked.
        def new_board(profile):
            return RustApplicationBoard(firmware_profile=profile, storage_profile='profile',
                                        camera_settings=camera_settings, discovery=False,
                                        countdown_dials=countdown_dials,
                                        cpu_backend=self.ROM_START_CPU_BACKEND if rom_start else None,
                                        translated_code_megabytes=self.TRANSLATED_CODE_MEGABYTES,
                                        quantum=self._execution['scheduling_quantum'], **board_start)
        # Another board of this run's own start, for a body that restarts with other hardware (`_restart`).
        self._new_board = new_board
        self.board = new_board(profile)
        self.output.mkdir(parents=True, exist_ok=True)
        if self.card is not None:
            emulate_sd_card(self.card.card, 0, self.output / 'card-start', board=self.board,
                            mode=self.card.start_mode, quantum=self._execution['scheduling_quantum'],
                            clock=clock, no_led=True)
        from .focalized_ui_display import Xt3FocalizedUIDisplay
        from .focalized_ui_menu import Xt3FocalizedUIMenu
        # None in a build without the Focalized UI X-T3 root.
        self.focalized_ui_display = Xt3FocalizedUIDisplay.from_symbols(self.symbols)
        self.focalized_ui_menu = (None if self.focalized_ui_display is None else
                                  Xt3FocalizedUIMenu(self.symbols, self.focalized_ui_display,
                                                     self.card.build / 'mods.elf'))
        self.guide, self._closed = None, False
        self._frame, self._frame_at, self._start_instructions = None, 0, 0
        self._settings_watch_reference = settings_watch_reference
        self._settings_watch_mode = settings_watch_mode
        self._settings_watch = None
        self._watch_drained_at = 0
        self.last_settings_watch = None
        self._last_settings_watch_obj = None
        # The shared display sampler's interval mark (tools.walkthroughs.display).
        self._last_recording_sample = -1
        # ADC dial channel -> the level set_position left it at; an unset dial holds its baseline sample.
        self._dial_levels = {}
        # Switch control -> the debug key set_position left it at; an unset switch holds the board's reset levels.
        self._switch_keys = {}
        from .mod_commits import ModCommits
        # None for a stock inventory or a build without lib/menu/xpp's commit call.
        self.mod_commits = None if self.card is None else ModCommits.from_card(self.card)
        self._commit_calls = []
        clock_note = (f'Clock {clock[0]}:{clock[1]} instructions per tick and the scheduling quantum are '
                      'declared, not measured') if clock is not None else (
                      'The graph declares no execution clock: the board runs at its 1:1 default, so '
                      'instruction counts are not wall time')
        if self.card is None:
            start_fixture = dict(
                description='Strict XP4 graph-board stock start of the camera firmware',
                configuration=profile.boot_inputs['configuration_id'],
                limits='The registered update loaded by the checked boot graph; no mod SD card image, hooks or '
                       'runtime installation. ' + clock_note)
        else:
            start_fixture = dict(
                description='Strict XP4 graph-board start of the FujiMod SD card image',
                configuration=profile.boot_inputs['configuration_id'], card=self.card.identity(),
                limits=(rom_limits if rom_start else
                        'Route start: the expanded ffboot.bin in RAM and the loader handoff block restored; '
                        'the boot ROM SD card read is not executed. ') + clock_note)
        self.fixtures = [
            start_fixture,
            dict(description='Settings requested before cold boot', settings=CAMERA_SETTINGS,
                 limits='Written into the settings records the firmware reads at power-on'),
            dict(description='Declared preboot SD card files', files=file_identity(card_files),
                 limits='Initial media only; subsequent reads and writes execute stock FAT/SD code'),
        ]
        if self.movie_recording is not None:
            self.fixtures.append(dict(
                description='Declared movie recording devices', recording={
                    key: value for key, value in self.movie_recording.items() if key != 'basis'},
                limits=('The video encoder writes flat grey H.264 pictures of the declared size; it is not a '
                        'recorded scene. ' + ' '.join(self.movie_recording['basis'].values()))))
        self._idle_inputs()
        self._boot()

    def _idle_inputs(self):
        if self._adc is not None:
            for channel, sample in AdcLadder(self._adc).baseline().items():
                self.board.set_adc_input(channel, sample)
        if self.gpio is not None:
            # Declared idle levels only; undeclared pads keep the profile's startup word.
            for port, pin, high in self.gpio.idle():
                self.board.set_gpio_input(port, pin, high)

    def _restart(self, profile):
        """Cold boot this stock run's start again on `profile`, as if the camera had been switched off, changed and
        switched on. Settings and card files go back to the start's own. The guide's clock and a stock run's guest
        budget go on from where the last board stopped. Returns the new boot's evidence."""
        if self.card is not None:
            raise ValueError(f'{self.BODY} walkthroughs restart a stock start only')
        budget = getattr(self, 'guest_budget', None)
        if budget is not None:
            budget.leave()
        elapsed = self.board.instructions - self._start_instructions
        self.board.native.close()
        self.board = self._new_board(profile)
        if budget is not None:
            budget.arm(self.board)
        self._frame, self._frame_at, self._start_instructions = None, 0, self.board.instructions - elapsed
        self._idle_inputs()
        first = self.boot_run
        self._boot()
        restarted, self.boot_run = self.boot_run, first
        self.fixtures[0]['evidence'] = first
        return restarted

    def starts_from_rom(self, inventory):
        """Whether the run starts at the boot ROM reset vector (a flash-loader card image) and not at the loader's return."""
        return self.card is not None and inventory.start_mode == 'rom'

    def rom_start(self, catalog, card_files):
        """Board options and fixture limits of a flash-loader SD card's start: the camera's boot buttons are held,
        so the boot ROM reads the card's own first stage."""
        from tools.emulator.prepare.xp4_rom_start import rom_start_options
        return (rom_start_options(catalog.firmware_id, self.card.card, card_files),
                'ROM start: every core at the boot ROM reset vector, the SD card\'s ffinit.bin and ffboot.bin read '
                'from the emulated SD card by the ROM. ')

    # Execution

    def _watch_native(self):
        return getattr(self.board, 'native', self.board)

    def _should_watch_settings(self):
        from tools.sd_boot import xp4_settings_watch
        if getattr(self, '_settings_watch_mode', None) == 'record':
            return True
        if getattr(self, 'card', None) is None or getattr(self, 'target', None) is None:
            return False
        persistent = (self.target.get('audit') or {}).get('persistent') or {}
        return all(name in persistent for name in xp4_settings_watch.WALKTHROUGH_RANGE_NAMES)

    def _resolve_settings_watch_reference(self):
        from tools.sd_boot import xp4_settings_watch
        explicit = getattr(self, '_settings_watch_reference', None)
        if explicit is not None:
            path = Path(explicit)
            if not path.is_file():
                raise FileNotFoundError(f'Settings watch reference not found: {path}')
            return path
        env_ref = os.environ.get('FUJIMOD_SETTINGS_WATCH_REFERENCE')
        if env_ref:
            path = Path(env_ref)
            if not path.is_file():
                raise FileNotFoundError(f'Settings watch reference not found: {path}')
            return path
        default_ref = xp4_settings_watch.default_reference_path(self.catalog.firmware_id, root=self.catalog.root)
        return default_ref if default_ref.is_file() else None

    def _run_step(self, instructions):
        board = self.board
        board.run_instructions(instructions)
        if board.failure is not None:
            raise RuntimeError(f'Strict {self.BODY} execution failed: {board.failure}')
        watch = getattr(self, '_settings_watch', None)
        if watch is not None and watch.active:
            from tools.sd_boot import xp4_settings_watch
            if board.instructions - self._watch_drained_at >= xp4_settings_watch.DEFAULT_DRAIN_INSTRUCTIONS:
                watch.drain(self._watch_native(), rearm=True)
                self._watch_drained_at = board.instructions
        frames = board.scanout_frames()
        if frames and (self._frame is None or frames[-1]['sequence'] != self._frame['sequence']):
            self._frame, self._frame_at = frames[-1], board.instructions
            if self.guide is not None and not self._closed:
                self.guide.frame(self._frame_image(), self._seconds())
        elif self.guide is not None and not self._closed:
            self._sample_starting_poster()
        for probe in tuple(self.__dict__.get('_probes', ())):
            probe()

    @contextmanager
    def probing(self, probe):
        """Call `probe()` after every executed slice while the block runs, also inside a key's hold, wait and
        settle: for state that changes faster than a press settles, such as a message shown while a key is still
        down. A probe only reads RAM and the newest frame. With no probe the run loop is unchanged."""
        probes = self.__dict__.setdefault('_probes', [])
        probes.append(probe)
        try:
            yield
        finally:
            probes.remove(probe)

    def _sample_starting_poster(self):
        """Record the run's starting poster from the scanout the output shows.

        A body can compose a page without publishing a new LCDC frame, as the
        X-Processor 4 Focalized UI's GL page does when it writes the registered
        target instead of re-registering it. `board.scanout_frames()` then keeps
        reporting the frame preparation ended on, `guide.frame` is never called,
        and the report finishes with steps but no poster, which release grading
        refuses. The frame the output still shows is the honest starting poster.
        """
        guide = self.guide
        if getattr(guide, '_preparing', True) or guide.recording.has_poster or self._frame is None:
            return
        guide.frame(self._frame_image(), self._seconds())

    def _run(self, instructions):
        watch = getattr(self, '_settings_watch', None)
        if watch is None or not watch.active:
            self._run_step(instructions)
            return
        from tools.sd_boot import xp4_settings_watch
        step_limit = xp4_settings_watch.DEFAULT_DRAIN_INSTRUCTIONS
        remaining = instructions
        while remaining > 0:
            step = min(remaining, step_limit)
            self._run_step(step)
            remaining -= step

    def settled_picture(self, instructions):
        """The LCD after the camera ran on for `instructions` with its inputs as they are."""
        self._run(instructions)
        return self.capture()

    def hold_input(self, instructions):
        """Run with the inputs as they are for the guest time `instructions` take at the declared clock.

        An idle guest's clock runs ahead of its instructions, so a button held for an instruction count alone
        stays down for seconds of guest time over a resting screen and stock auto-repeats it."""
        per, ticks = self._clock
        deadline, remaining = self.board.virtual_ticks + instructions * ticks // per, instructions
        while remaining > 0 and self.board.virtual_ticks < deadline:
            step = min(self.HOLD_STEP_INSTRUCTIONS, remaining)
            self._run(step)
            remaining -= step

    def wait_until(self, predicate, description, *, instruction_limit=None, seconds=None, track_frames=True):
        """Run until `predicate()`, at most `instruction_limit` instructions or `seconds` of presentation time (the
        lesser when both are given; the profile's render limit when neither is). `track_frames` is the shared
        guides' choice of what a wait records: here every scanned-out frame is, in any wait."""
        limit = self._execution['max_render_instructions'] if instruction_limit is None else instruction_limit
        if seconds is not None:
            # Presentation time at the declared clock, the rate `_seconds` converts to.
            spoken = round(seconds * 1e9)
            limit = spoken if instruction_limit is None else min(limit, spoken)
        end = self.board.instructions + limit
        while True:
            value = predicate()
            if value:
                return value
            if self.board.instructions >= end:
                raise TimeoutError(f'{self.BODY} walkthrough timed out waiting for {description}: {self.state()}')
            self._run(self._execution['step_instructions'])

    def _settle(self, quiet):
        """Run until no new frame was scanned out for `quiet` instructions."""
        start = self.board.instructions
        limit = self._execution['max_render_instructions']
        while (self.board.instructions - max(self._frame_at, start) < quiet
               and self.board.instructions - start < limit):
            self._run(self._execution['step_instructions'])

    def settle(self, quiet):
        """Run until no new frame was scanned out for `quiet` instructions (slow vector redraws)."""
        self._settle(quiet)

    STOCK_STILL_INSTRUCTIONS = 4_000_000_000  # longer than the ~3 s SET UP's mode change shuts stock's menu
    STOCK_STILL_LIMIT_INSTRUCTIONS = 60_000_000_000

    def wait_stock_still(self, quiet=STOCK_STILL_INSTRUCTIONS, limit=STOCK_STILL_LIMIT_INSTRUCTIONS):
        """Run until stock's UI mode, menu flag and cursor row have held for `quiet` instructions: a hand-off
        walks stock's menu with injected keys, and a camera key pressed meanwhile cancels it."""
        last = [self.stock_state() + (self.cursor_row(),), self.board.instructions]

        def still():
            now = self.stock_state() + (self.cursor_row(),)
            if now != last[0]:
                last[:] = [now, self.board.instructions]
            return self.board.instructions - last[1] >= quiet
        self.wait_until(still, 'the stock hand-off to finish', instruction_limit=limit)

    def _seconds(self):
        # Presentation time only: instructions at the declared clock, not a camera measurement.
        return (self.board.instructions - self._start_instructions) / 1e9

    @property
    def ticks_per_second(self):
        """Guest ticks per presentation second: the board's tick-per-instruction ratio at the
        presentation rate of 1e9 instructions per second (`_seconds`)."""
        return round(self.board.virtual_ticks / self.board.instructions * 1e9)

    def _boot(self):
        starting = self.__dict__.pop('_starting', None)
        if starting is not None:
            starting()
        boot = self.catalog.data['boot']
        record = self.catalog.modes['record']
        self.wait_until(lambda: self.mode() == record and self._drawn(), 'a drawn REC screen after boot',
                        instruction_limit=boot['budget'])
        rec_at = self.board.instructions
        # A body may declare the RAM word whose bits say REC initialization is complete: before that, stock drops
        # the REC screen's keys (the X-T4 holds a UI lock until its media initialization sets its bit).
        ready = boot.get('rec_initialized')
        if ready is not None:
            address, mask = ready['address'], ready['mask']
            self.wait_until(lambda: self.u32(address) & mask == mask, 'REC initialization to complete',
                            instruction_limit=boot['budget'] - self.board.instructions)
        while self.board.instructions < boot['rec_hold_until']:
            self._run(self._execution['step_instructions'])
            if self.mode() != record:
                raise RuntimeError(f'Left REC during the post-boot hold: {self.state()}')
        self._settle(self._execution['quiet_instructions'])
        self.boot_run = dict(rec_instructions=rec_at, ready_instructions=self.board.instructions)
        self.fixtures[0]['evidence'] = self.boot_run

    def _drawn(self):
        if self._frame is None:
            return False
        rgba = bytes(self._frame['rgba'])
        first = rgba[:4]
        return sum(rgba[i:i + 4] != first for i in range(0, len(rgba), 4 * 16)) > 300

    # Observation (RAM reads only)

    def read(self, address, size):
        return bytes(self.board.read_memory(address, size))

    def card_file(self, path):
        """Observe guest-written or preloaded FAT media without changing card or guest state."""
        return bytes(self.board.card_medium(0).read(path))

    def u32(self, address):
        return struct.unpack('<I', self.read(address, 4))[0]

    def word(self, address):
        """The guest word at an address or a linked mod symbol, as the shared walkthroughs read it."""
        if isinstance(address, str):
            address = self.symbols[address]
        return self.u32(address)

    def mode(self):
        """The UI mode byte (REC 3)."""
        return self.read(self._observation['ui_mode'], 1)[0]

    def ui_word(self):
        """The whole UI mode word; its upper bytes change with the screen owner."""
        return self.u32(self._observation['ui_mode'])

    def stock_state(self):
        """(UI mode word, menu flag): equal to its value in REC with no menu until a stock screen opens."""
        return (self.ui_word(), self.menu_open())

    def frame_sequence(self):
        return None if self._frame is None else self._frame['sequence']

    def menu_open(self):
        return self.u32(self._observation['menu_open'])

    def cursor_row(self):
        return self.u32(self._observation['menu_cursor_row'])

    def state(self):
        return dict(instructions=self.board.instructions, ui_word=hex(self.ui_word()), menu_open=self.menu_open(),
                    cursor_row=self.cursor_row(),
                    frame=None if self._frame is None else self._frame['sequence'])

    def stock_address(self, name):
        """A located stock address from the mod target (decomp/mods/targets/<id>.json)."""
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
        """The rows of a stock menu table as the firmware currently links it: key, child
        table and the 0x30-byte resource record's twelve words, up to the end-row key."""
        layout = {field['name']: field['offset'] for field in self.target['menu_layout']['table_header']['fields']}
        end = int(self.target['menu_layout']['row_end'], 16)
        stride = self.target['menu_layout']['key_list']['stride']
        rows, resources = self.u32(header + layout['rows']), self.u32(header + layout['resources'])
        table = []
        for index in range(64):
            key, child = struct.unpack('<II', self.read(rows + stride * index, 8))
            if key == end:
                return table
            table.append(dict(key=key, child=child, words=list(struct.unpack('<12I', self.read(resources + 0x30 * index, 0x30)))))
        raise ValueError(f'Menu table {header:#x} has no end row')

    def unsupported(self, control):
        """Why a physical control cannot be driven, or None."""
        return self._unsupported.get(control)

    def execution_provenance(self):
        return dict(execution_mode='strict', substitutions=[], continuations=[],
                    started_from=dict(kind='cold', execution_mode='strict', ancestry=[]))

    # Recording

    def start_recording(self, guide):
        from .focal_coverage import FocalMenuCoverage
        self.guide, self._closed = guide, False
        self._start_instructions = self.board.instructions
        if self.menu_coverage is None and getattr(self, 'card', None) is not None:
            self.menu_coverage = FocalMenuCoverage.for_camera(self, self.card.build, self.target)
        if guide is not None:
            guide.report['fixtures'].extend(self.fixtures)
            record = dict(configuration_id=self.catalog.profile.boot_inputs['configuration_id'])
            if self.card is not None:
                record['card'] = self.card.identity()
            guide.report['profile'] = record
            guide.report['limits'] = self.LIMITS.format(start=self.start)
        if getattr(self, 'mod_commits', None) is not None:
            self.board.instruction_observer = self._instruction
            for core in range(len(self.board.cpus)):
                self.board.instruction_points(core, [self.mod_commits.entry])
        if self._should_watch_settings():
            native = self._watch_native()
            if hasattr(native, 'memory_watch_begin'):
                from tools.sd_boot import xp4_settings_watch
                ranges = xp4_settings_watch.walkthrough_ranges(
                    self.catalog.firmware_id,
                    target=self.target,
                    board=self.board,
                    root=self.catalog.root,
                )
                if getattr(self, '_settings_watch_mode', None) == 'record':
                    watch = xp4_settings_watch.SettingsWatch(ranges, ())
                else:
                    code_ranges = xp4_settings_watch.mod_code_ranges(self.card)
                    ref_path = self._resolve_settings_watch_reference()
                    reference = (xp4_settings_watch.load_reference(ref_path, ranges)
                                 if ref_path is not None else None)
                    watch = xp4_settings_watch.SettingsWatch(ranges, code_ranges, reference)
                watch.begin(native)
                self._settings_watch = watch
                self._watch_drained_at = self.board.instructions

    @contextmanager
    def count_entries(self, names):
        """Count the calls of these stock routines while the block runs: `{name: calls}`."""
        counts = dict.fromkeys(names, 0)
        counted = {self.stock_address(name): name for name in names}
        board, observer = self.board, self.board.instruction_observer
        own = [self.mod_commits.entry] if observer is not None else []

        def count(cpu, core, pc):
            if pc in counted:
                counts[counted[pc]] += 1
            else:
                observer(cpu, core, pc)

        board.instruction_observer = count
        for core in range(len(board.cpus)):
            board.instruction_points(core, sorted({*own, *counted}))
        try:
            yield counts
        finally:
            board.instruction_observer = observer
            for core in range(len(board.cpus)):
                board.instruction_points(core, own)

    def _instruction(self, cpu, core, pc):
        """Instruction point on `xpp_menu_property_choose`: note the property and key the CPU passes and the
        item it names. Reads registers and RAM only; execution resumes unchanged."""
        from fujimod.emulator import registers
        if pc != self.mod_commits.entry:
            raise RuntimeError(f'Unexpected {self.BODY} instruction point {pc:#x}')
        if self.mod_commits.call != 'xpp_menu_property_choose':
            entry = cpu.reg_read(registers.R0)
            self._commit_calls.append(dict(entry=entry, instructions=self.board.instructions,
                                           item=self.mod_commits.item_entry(entry, self.board.read_memory)))
            return
        prop, key = cpu.reg_read(registers.R0), cpu.reg_read(registers.R1)
        self._commit_calls.append(dict(property=prop, key=key, instructions=self.board.instructions,
                                       item=self.mod_commits.item(prop, self.board.read_memory)))

    def _record_mod_commit(self, index, calls, count):
        """One observed call that the engine counted as its one commit of the press is an interaction
        with the declared item's menu row (a refused call or a stock row records nothing)."""
        if len(calls) != 1 or self.u32(self.mod_commits.commits) != count + 1:
            return
        call, item = calls[0], calls[0]['item']
        if item is None or 'menu' not in item['surfaces']:
            return
        if 'entry' in call:
            self.guide.interaction('menu', item['identity'], input_index=index,
                                   native_call=self.mod_commits.call, entry=call['entry'],
                                   instructions=call['instructions'])
            return
        if not 0 <= call['key'] < item['choice_count']:
            return
        self.guide.interaction('menu', item['identity'], input_index=index,
                               native_call='xpp_menu_property_choose', property=hex(call['property']),
                               option=call['key'], instructions=call['instructions'])

    def begin_segment(self):
        self._start_instructions = self.board.instructions

    def _frame_image(self):
        from fujimod.recording import Frame
        frame = self._frame
        rgba = bytes(frame['rgba'])
        rgb = bytearray(len(rgba) // 4 * 3)
        for channel in range(3):
            rgb[channel::3] = rgba[channel::4]
        return Frame.rgb(frame['width'], frame['height'], bytes(rgb))

    def capture(self):
        self._settle(self._execution['quiet_instructions'])
        if self._frame is None:
            raise RuntimeError('No LCD frame was scanned out')
        if self.guide is not None:
            self.guide.report.setdefault('captures', []).append(dict(
                sequence=self._frame['sequence'], width=self._frame['width'], height=self._frame['height'],
                frame_instructions=self._frame_at, instructions=self.board.instructions, state=self.state()))
        return self._frame_image()

    def pixels(self, box):
        """RGB tuples of the newest scanned-out frame inside (left, top, right, bottom)."""
        frame = self._frame
        width, rgba = frame['width'], bytes(frame['rgba'])
        left, top, right, bottom = box
        return [tuple(rgba[4 * (y * width + x):4 * (y * width + x) + 3])
                for y in range(top, bottom) for x in range(left, right)]

    def stop_recording(self):
        self._closed = True
        watch = getattr(self, '_settings_watch', None)
        if watch is None:
            return
        self._settings_watch = None
        from tools.sd_boot import xp4_settings_watch
        watch.drain(self._watch_native(), rearm=False)
        report = watch.result()
        self.last_settings_watch = report
        self._last_settings_watch_obj = watch
        if self.guide is not None:
            self.guide.report['settings_store_watch'] = report
        if getattr(self, '_settings_watch_mode', None) != 'record':
            if report['result'] == 'fail':
                raise AssertionError(xp4_settings_watch.format_failure(report))
            if report['result'] == 'unchecked':
                raise RuntimeError(f"Settings store watch unchecked: {report['reason']}")

    def verify_option(self, item, option, verify):
        """The illustrated postconditions of the latest native commit of `item` (focal_coverage)."""
        if self.menu_coverage is None:
            raise ValueError('Option verification requires a build with a catalog menu manifest')
        self.menu_coverage.verify_option(item, option, verify)

    def restart_with_sd_card(self, *, without=(), starting=None,
                             description='Cold start with the files the SD card held'):
        """Power the camera off and start it again with its SD card: a fresh board boots the same FujiMod card
        image holding the files the camera's card holds now, less the paths in `without` (a file deleted while
        the camera was off). The card is formatted anew from those files, so it is the same files and not the same
        sectors. Nothing else survives: the fresh board has the catalog's settings store, not what stock held in
        RAM or saved at power-off, and its controls are at their declared positions.

        `starting()` runs at the fresh board's first instruction, before the wait for the shooting screen: for keys
        that are down while the camera starts.

        The new board is built by this class's own construction with the options the body's camera gave it the
        first time (the body's constructor has prepared the catalog by then, and is not run again). What a body
        sets on the board after that construction (the stock-lens profile's scene) is not set again."""
        from tools.emulator.prepare.card import CardFiles
        from tools.emulator.prepare.xp4_rom_start import RESERVED
        guide = self.guide
        if self.card is None or guide is None or self._closed:
            raise ValueError('Restarting requires a card image run with a recording guide')
        old = self.board
        view = CardFiles.for_board(old)
        self.wait_until(lambda: not view.state()['busy'], 'the SD card idle before the restart', seconds=10)
        dropped = {path.upper() for path in without}
        kept, held = {}, set()

        def collect(entries):
            for entry in entries:
                if entry['kind'] == 'directory':
                    collect(entry['children'])
                    continue
                path = entry['path'].removeprefix('/')
                held.add(path.upper())
                if path.lower() not in RESERVED and path.upper() not in dropped:
                    kept[path] = bytes(view.read(entry['path']))
        collect(view.tree()['entries'])
        if dropped - held:
            raise ValueError(f'The SD card holds no {sorted(dropped - held)} to leave out')
        elapsed = old.instructions - self._start_instructions
        fixtures, coverage, output = len(guide.report['fixtures']), self.menu_coverage, self.output
        restarts = getattr(self, '_restarts', 0)
        self.stop_recording()
        self.guide = None
        old.instruction_observer = None
        old.native.close()
        for name in ('_photo_inventory_value', '_last_photo', '_mode_dial', '_shoot_without_lens', '_probes',
                     '_photo_store'):
            self.__dict__.pop(name, None)
        # The card start writes its report beside the first start's, one directory a restart.
        self._restarts, self._starting = restarts + 1, starting
        XT3Camera.__init__(self, self.inventory, output / f'restart-{self._restarts}', catalog=self.catalog,
                           card_files=kept, **self._board_options)
        self.output = output
        self.menu_coverage = coverage
        self.start_recording(guide)
        del guide.report['fixtures'][fixtures:]
        self._start_instructions = self.board.instructions - elapsed
        guide.report['fixtures'].append(dict(
            description=description, evidence=self.boot_run, files=sorted(kept), without=sorted(dropped),
            limits='A fresh board and settings store; the SD card is formatted anew with the files the camera\'s '
                   'card held when it was switched off.'))

    def rebind(self, output):
        """Continue in a forked copy of a booted process with a fresh output and no guide."""
        if self.guide is not None and not self._closed:
            raise RuntimeError('Rebind requires the previous recording to be stopped')
        self.output, self.guide, self._closed = Path(output), None, False
        return self

    # Declared menu rows, as the shared guides name them (`ref(menu=...)`); the X100VI look's menu

    def _menu_nodes(self):
        if not hasattr(self, '_declared_menu_nodes'):
            self._declared_menu_nodes = tree_nav.MenuNodes(self)
        return self._declared_menu_nodes

    def menu_reference(self, reference):
        """The captions of a declared row and of the pages above it, without UI input."""
        return self._menu_nodes().describe(reference)

    def select_menu_item(self, reference):
        """Focus a declared row with the keys, from wherever the menu is."""
        return self._menu_nodes().select(reference)

    def open_menu_item(self, reference):
        """Focus a declared row and choose it."""
        return self._menu_nodes().open(reference)

    @property
    def menu_inventory(self):
        """The walkthrough inventory of the image's menu manifest, or None before a recording and without one."""
        return None if self.menu_coverage is None else self.menu_coverage.inventory

    def menu(self):
        """The open list of a stock setting this image adds options to, or on the Focal page of a declared lib/menu
        item, as the shared hero evidence reads it."""
        if self.menu_inventory is None:
            raise ValueError('An option list is read on a build with a catalog menu manifest')
        if not self.focalized_ui_menu.tree_open(self.board):
            return self.menu_coverage.option_list()
        return tree_nav.option_list(self, self.menu_inventory.stock_rows)

    # Focalized UI (RAM reads only)

    def published_snapshot(self):
        """The Focal menu's AppSnapshot, or None while its page is closed or the build has none."""
        menu = self.focalized_ui_menu
        return None if menu is None else menu.snapshot(self.board)

    def page_kind(self):
        """rows, picker, editor, keyboard, busy or quick: what the Focal page shows (None without a menu reader)."""
        menu = self.focalized_ui_menu
        return None if menu is None else menu.page_kind(self.board)

    def disabled_choices(self):
        menu = self.focalized_ui_menu
        return None if menu is None else menu.disabled_choices(self.board)

    def injected_keys(self):
        """The count of key events lib/menu has injected into stock's menu (a RAM read of its counter)."""
        return self.mod_value('xpp_menu_injected_keys')

    def quick_state(self):
        """The Focal Q screen's published state (focalized_ui_menu.QuickState)."""
        return self.focalized_ui_menu.quick_state(self.board)

    def focal_health(self):
        """active, error, unfit labels and blank layer overflows (focalized_ui_display.Health)."""
        return self.focalized_ui_display.health(self.board)

    def focal_status(self):
        """The host's laid out, requested and presented counters and the last input's change."""
        return self.focalized_ui_display.status(self.board)

    # Movie capture (the stock record-movie guide)

    def start_scene(self):
        """No declared sensor scene: the movie encoder writes flat grey pictures (`movie_recording.json`)."""

    def record_mode(self):
        """Stock's INPUT eRecordMode byte (walkthrough.json observation.record_mode)."""
        return self.read(self._observation['record_mode']['address'], 1)[0]

    def _movies(self):
        """Movie files in the camera folders of the guest-written FAT: card path -> bytes. The card is the medium of
        the first SD slot, as `card_file` reads it; the board refuses it mid-transfer (NativeError)."""
        extension = self._observation['record_mode']['movie_extension']
        found = {}

        def walk(entries):
            for entry in entries:
                if entry['kind'] == 'directory':
                    walk(entry.get('children') or ())
                elif entry['path'].upper().startswith('/DCIM/') and entry['path'].upper().endswith(extension):
                    found[entry['path']] = entry['bytes']
        walk(json.loads(self.board.card_medium(0).tree()))
        return found

    def _shutter_pads(self):
        """The shutter button's half and full press pads, (port, pin, active level) each, from the body catalog's
        connections in the order the physical control lists them (S1, then S2)."""
        selected = self._catalog_selection()
        connections ={row['id']: row for row in selected['body']['connections']}
        names = selected['physical_controls']['controls']['shutter_button'].get('connection_ids') or ()
        pads = []
        for name in names:
            signals = [s for s in connections[name]['signals'] if s['kind'] == 'gpio']
            if len(signals) != 1 or type(signals[0].get('active_level')) is not bool:
                raise NotImplementedError(f'{name} is not one GPIO pad with a declared active level')
            pads.append((signals[0]['port'], signals[0]['pin'], signals[0]['active_level']))
        if len(pads) != 2:
            raise NotImplementedError('The shutter button declares no half and full press pads')
        return pads

    def half_press_shutter(self, *, until):
        """Hold the shutter button at its half press (S1) until `until`, then let it go."""
        port, pin, active = self._shutter_pads()[0]
        index = self.guide.input('shutter_button', True, self._seconds()) if self.guide is not None else None
        self.board.set_gpio_input(port, pin, active)
        try:
            self.wait_until(until, 'the effect of the shutter half press')
        finally:
            self.board.set_gpio_input(port, pin, not active)
            if self.guide is not None:
                self.guide.input('shutter_button', False, self._seconds())
        self._settle(self._execution['quiet_instructions'])
        return index

    def _movie_press(self, pads):
        """One shutter press on the catalog pads: S1 0.1 s before S2, S2 held 0.8 s, both let go, then 0.1 s
        released (the timing local FujiMod movie plans pressed; presentation time, not a camera timing)."""
        (half, full) = pads
        try:
            self.board.set_gpio_input(half[0], half[1], half[2])
            self._run(100_000_000)
            self.board.set_gpio_input(full[0], full[1], full[2])
            self._run(800_000_000)
        finally:
            self.board.set_gpio_input(full[0], full[1], not full[2])
            self.board.set_gpio_input(half[0], half[1], not half[2])
        self._run(100_000_000)

    def _enter_movie_record_mode(self):
        """Drive the drive dial to its declared movie level until eRecordMode is movie. Returns how it was entered."""
        located = self._observation['record_mode']
        dial = located['drive_dial']
        if self.record_mode() != located['movie']:
            self.board.set_adc_input(dial['channel'], dial['movie'])
            self.wait_until(lambda: self.record_mode() == located['movie'], 'stock movie record mode', seconds=5)
        self._settle(self._execution['page_quiet_instructions'])
        return dict(drive_adc=dict(channel=dial['channel'], sample=dial['movie']))

    def take_movie(self, seconds=1):
        """Drive dial to movie (its declared ADC level), a shutter press to start, `seconds` of presentation time,
        a shutter press to stop, then one new complete movie file on the SD card. The dial stays at movie.

        The movie encoder is a board declaration: without the declared movie recording devices
        (`movie_recording.json`, XT3_MOVIE_RECORDING=1) the board has no encoder and the guide refuses here."""
        from fujimod._native.emulator import NativeError
        from emulator.viewer.xp5.walkthrough import movie_summary
        if not seconds > 0:
            raise ValueError('A movie requires a positive duration')
        located = self._observation.get('record_mode')
        if located is None:
            raise NotImplementedError(f'No {self.BODY} record mode declaration')
        if self.movie_recording is None:
            raise NotImplementedError(f'The {self.BODY} board declares no movie encoder (XT3_MOVIE_RECORDING=1)')
        route = self._enter_movie_record_mode()
        entered = dict(ui_word=hex(self.ui_word()), record_mode=self.record_mode(), **route,
                       instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks)
        try:
            before = self._movies()
        except NativeError as error:
            raise RuntimeError(f'No complete SD card inventory before the movie: {error}') from None
        pads = self._shutter_pads()
        index = self.guide.input('shutter_button', True, self._seconds()) if self.guide is not None else None
        self._movie_press(pads)
        started = self.board.virtual_ticks
        self._run(round(seconds * 1e9))
        self._movie_press(pads)
        stopped = self.board.virtual_ticks
        if self.guide is not None:
            self.guide.input('shutter_button', False, self._seconds())
        movie = {}

        def saved():
            try:
                fresh = sorted(path for path in self._movies() if path not in before)
            except NativeError:
                return False
            if len(fresh) > 1:
                raise RuntimeError('One recording saved more than one movie file')
            if not fresh:
                return False
            try:
                summary = movie_summary(self.card_file(fresh[0]))
            except (NativeError, ValueError):
                return False
            movie.update(summary, path=fresh[0])
            return True
        # 20 presentation seconds as an explicit instruction limit: `seconds` alone is capped at
        # max_render_instructions (0.8 s), shorter than the firmware takes to close the file.
        self.wait_until(saved, 'a new complete movie file on the SD card', instruction_limit=20_000_000_000)
        self._settle(self._execution['quiet_instructions'])
        movie.update(recording_ticks=stopped - started, movie_mode=entered)
        if self.guide is not None:
            self.guide.report.setdefault('movies', []).append(dict(
                movie, input_index=index, instructions=self.board.instructions,
                virtual_ticks=self.board.virtual_ticks))
        return movie

    def observe_recorded_movie(self, movie):
        """Decode every video frame of the guest-written card file on the host."""
        from emulator.viewer.xp5.walkthrough import decode_movie
        shown = decode_movie(self.card_file(movie['path']))
        if self.guide is not None:
            self.guide.report.setdefault('movie_decodes', []).append(dict(shown, path=movie['path']))
        return shown

    # Physical input

    def _control_inputs(self, control):
        """The ADC channel samples, the GPIO pad and the input name `control` drives."""
        ladder = AdcLadder(self._adc) if self._adc is not None else None
        bindings = (self.catalog.data['inputs']['bindings']
                    if ladder is not None or self.gpio is not None else {})
        if control not in bindings and self.SHARED_KEYS.get(control) in bindings:
            control = self.SHARED_KEYS[control]
        try:
            presses = ladder.presses(control, bindings) if ladder is not None else {}
        except KeyError:
            presses = {}
        pad = self.gpio.press(bindings.get(control)) if self.gpio is not None else None
        if not presses and pad is None:
            reason = self.unsupported(control)
            raise NotImplementedError(reason or f'No {self.BODY} input binding for {control}')
        return ladder, presses, pad, bindings[control]

    def hold_until(self, control, until, *, description=None, instruction_limit=6_000_000_000):
        """Hold one declared input down until `until()` holds (at most `instruction_limit`), then release it
        and let the screen settle. Returns the guide's input index of the press edge."""
        ladder, presses, pad, name = self._control_inputs(control)
        index = self.guide.input(name, True, self._seconds()) if self.guide is not None else None
        for channel, sample in presses.items():
            self.board.set_adc_input(channel, sample)
        if pad is not None:
            self.board.set_gpio_input(pad['port'], pad['pin'], pad['active'])
        try:
            self.wait_until(until, description or f'{control} held until its effect',
                            instruction_limit=instruction_limit)
        finally:
            if ladder is not None:
                baseline = ladder.baseline()
                for channel in presses:
                    self.board.set_adc_input(channel, baseline[channel])
            if pad is not None:
                self.board.set_gpio_input(pad['port'], pad['pin'], pad['idle'])
            if self.guide is not None:
                self.guide.input(name, False, self._seconds())
        self._settle(self._execution['page_quiet_instructions'])
        return index

    def press(self, control, until=None, *, description=None, instruction_limit=None, capture=True, navigation=False):
        """Hold one declared ADC or GPIO input, release it, wait for its effect and the redraw.

        A control sets every channel its bound key names, so the X-T30 focus-stick
        press moves its ch9 and ch5 terms together; a GPIO-bound key drives its
        scanner pad instead. `until` is the state the press
        must cause; None means any change of the UI mode, menu flag or cursor row,
        or the Focal page opening or closing, and False means the press has no
        observed effect. A key to the X100VI look's open menu changes none of
        those: with None the press waits until the menu has presented what it
        laid out, and the guide waits for its own state. `capture` and
        `navigation` are the shared guides' choices of a picture taken after a
        key and its hold; this adapter takes none. Returns the guide's input
        index of the press edge (None outside a recording)."""
        ladder, presses, pad, name = self._control_inputs(control)
        ui = self.focalized_ui_menu
        in_tree = until is None and ui is not None and ui.tree_open(self.board)
        effect = lambda: (self.ui_word(), self.menu_open(), self.cursor_row(), ui is not None and ui.open(self.board))
        before = effect()
        coverage = self.menu_coverage if self.guide is not None and not self._closed else None
        place = coverage.observe() if coverage is not None else None
        index = None
        watch = self.guide is not None and getattr(self, 'mod_commits', None) is not None
        if watch:
            calls, count = len(self._commit_calls), self.u32(self.mod_commits.commits)
        if self.guide is not None:
            index = self.guide.input(name, True, self._seconds())
        for channel, sample in presses.items():
            self.board.set_adc_input(channel, sample)
        if pad is not None:
            self.board.set_gpio_input(pad['port'], pad['pin'], pad['active'])
        hold = ladder.hold_instructions if ladder is not None else self._execution.get(
            'step_instructions', 1)
        try:
            self._hold_input(name, hold)
        finally:
            if ladder is not None:
                baseline = ladder.baseline()
                for channel in presses:
                    self.board.set_adc_input(channel, baseline[channel])
            if pad is not None:
                self.board.set_gpio_input(pad['port'], pad['pin'], pad['idle'])
            if self.guide is not None:
                self.guide.input(name, False, self._seconds())
        self._released_input(name)
        if until is None and not in_tree:
            until = lambda: effect() != before
        if until:
            self.wait_until(until, description or f'the effect of {control}', instruction_limit=instruction_limit)
        page = (self.ui_word(), self.menu_open()) != before[:2]
        self._settle(self._execution['page_quiet_instructions' if page else 'quiet_instructions'])
        if in_tree and ui.tree_open(self.board):
            tree_nav.presented(self, description or f'the effect of {control}')
        if watch:
            self._record_mod_commit(index, self._commit_calls[calls:], count)
        if coverage is not None:
            coverage.record(place, index)
        return index

    def _hold_input(self, name, hold):
        """Keep the input `name` (the bound key) asserted: `hold` instructions, the ladder's or the body's step, as guest time at the declared clock."""
        self.hold_input(hold)

    def _released_input(self, name):
        """After the input `name` is released: nothing to wait for on a body whose hold is a fixed time."""

    def turn_dial(self, control, steps, *, until=None, description=None, instruction_limit=None):
        """Turn one declared endless command dial by firmware steps.

        A positive count is the declared increase direction. The steps are
        queued on the board's countdown-timer dial model at the declared phase
        pace; the firmware's own scanner polling decodes them into the
        increase/decrease keys. Edges per detent are not measured, so one step
        is one firmware step and no detent count is claimed. A body without a
        declared dial, or a board without the dial model, refuses.
        """
        if self.dials is None:
            raise NotImplementedError(f'No {self.BODY} dial declaration')
        try:
            self.dials.dial(control)
        except KeyError:
            raise NotImplementedError(f'{control} is not a declared {self.BODY} command dial') from None
        if type(steps) is not int or steps == 0:
            raise ValueError('A dial turn requires a nonzero step count')
        queued = self.board.turn_dial(control, steps)
        if self.guide is not None:
            self.guide.input(f'{control}.increase' if steps > 0 else f'{control}.decrease',
                             True, self._seconds())
        if until is not None:
            self.wait_until(until, description or f'the effect of {control}',
                            instruction_limit=instruction_limit)
        self._settle(self._execution['quiet_instructions'])
        if self.guide is not None:
            self.guide.input(f'{control}.increase' if steps > 0 else f'{control}.decrease',
                             False, self._seconds())
        return queued

    # Position dials (ADC ladder detents)

    def _switch(self, selected, control):
        """Whether `control` is a catalog switch; a switch without an `inputs.switches` declaration refuses."""
        declared = selected['physical_controls']['controls'].get(control) or {}
        if (declared.get('behavior') or {}).get('kind') != 'switch':
            return False
        if self.switches is None or control not in self.switches.switches:
            raise NotImplementedError(f'{control} is a {self.BODY} switch without declared GPIO pads, '
                                      'so its positions cannot be driven')
        return True

    def _switch_key(self, control):
        """The debug key whose levels hold the switch now: the last set_position, else the board's reset levels."""
        if control in self._switch_keys:
            return self._switch_keys[control]
        return self.switches.key_at(control, self.catalog.profile.board['gpio_input']['levels'])

    def _dial_channel(self, ladder, control, keys):
        """The ADC dial channel that carries the control's detents."""
        channels = set()
        for key in keys.values():
            try:
                channels.add(ladder.detent(key)[0])
            except KeyError:
                pass
        if len(channels) != 1:
            raise NotImplementedError(f'{control} is not a declared {self.BODY} ADC dial')
        return channels.pop()

    def control_position(self, control):
        """The position whose detent band holds the dial's current level, or whose pad levels hold the switch;
        None in an unbound band or at levels no position declares."""
        selected = self._catalog_selection()
        keys = self._position_keys(selected, control)
        if self._switch(selected, control):
            held = self._switch_key(control)
        else:
            if self._adc is None:
                raise NotImplementedError(f'No {self.BODY} ADC ladder declaration')
            ladder = AdcLadder(self._adc)
            channel = self._dial_channel(ladder, control, keys)
            held = ladder.detent_at(channel, self._dial_levels.get(channel, ladder.baseline()[channel]))
        return next((position for position, key in keys.items() if held is not None and key == held), None)

    def set_position(self, control, position, *, until=None, description=None, instruction_limit=None):
        """Turn a positional dial or move a switch to one catalog position and leave it there.

        A dial's ADC channel moves to the detent's declared level (an `inputs.adc` dial channel); a
        switch's GPIO pads move to the position's declared levels (`inputs.switches`). Either stays
        there: it is not pressed and released. Without `until`, returns once stock's key bitmap shows
        the position's key (its scanner row event) and a switch's other position keys are clear: stock
        has sampled the new level. `until` is the effect the move must cause in place of that check,
        for a turn the bindings engine consumes, whose event never reaches stock's key bitmap. Then
        the screen settles. A position the catalog leaves without a key, or an
        input without a declaration, refuses. Returns the guide's input index of the move (None
        outside a recording)."""
        selected = self._catalog_selection()
        keys = self._position_keys(selected, control)
        if position not in keys:
            raise ValueError(f'{position!r} is not a position of {control}')
        key = keys[position]
        if key is None:
            raise NotImplementedError(f'{control} position {position} has no catalog key')
        events = {row['name']: row['event'] for row in selected['control_ids']['debug_keys']}
        switch = self._switch(selected, control)
        if switch:
            try:
                contacts = self.switches.contacts(control, key)
            except KeyError:
                raise NotImplementedError(f'{key} is not a declared {self.BODY} {control} position') from None
            others = [events[other] for other in keys.values() if other is not None and other != key]
        else:
            if self._adc is None:
                raise NotImplementedError(f'No {self.BODY} ADC ladder declaration')
            try:
                channel, sample = AdcLadder(self._adc).detent(key)
            except KeyError:
                raise NotImplementedError(f'{key} is not a declared {self.BODY} dial detent') from None
            others = []
        event = events[key]
        index = self.guide.input(control, True, self._seconds()) if self.guide is not None else None
        if switch:
            for port, pin, high in contacts:
                self.board.set_gpio_input(port, pin, high)
            self._switch_keys[control] = key
        else:
            self.board.set_adc_input(channel, sample)
            self._dial_levels[channel] = sample
        if until is None:
            until = lambda: self.key_set(event) and not any(self.key_set(other) for other in others)
        self.wait_until(until, description or f'{control} at {position}', instruction_limit=instruction_limit)
        if self.guide is not None:
            self.guide.input(control, False, self._seconds())
        self._settle(self._execution['quiet_instructions'])
        return index

    def touch_screen(self, phase, x, y):
        """One finger's `phase` (start, move, end) at Focal screen pixel `x`, `y`, delivered to the touch chip
        as raw panel coordinates. The chip spaces reports itself; callers wait `touch_period` between inputs."""
        names = dict(start='press', move='drag', end='release')
        if phase not in names:
            raise ValueError('Touch phase must be start, move, or end')
        if self._touch is None:
            raise NotImplementedError(self.unsupported('touch') or f'No {self.BODY} touch panel declaration')
        raw = panel_point(self._touch, x, y)
        if self.guide is not None and not self._closed:
            self.guide.touch(phase, x, y, self._seconds())
        self.board.touch(names[phase], *raw)

    def _touch_wait(self, periods):
        target = self.board.virtual_ticks + periods * self.board.touch_period()
        self.wait_until(lambda: self.board.virtual_ticks >= target, 'the touch gesture pacing')

    def tap_screen(self, x, y, *, hold_periods=3, until=None):
        """Tap Focal screen pixel `x`, `y`: the finger rests `hold_periods` touch report periods, or until
        `until()` holds, then lifts and the screen settles."""
        self.touch_screen('start', x, y)
        if until is None:
            self._touch_wait(hold_periods)
        else:
            self.wait_until(until, 'touch held until its result')
        self.touch_screen('end', x, y)
        self._touch_wait(2)
        self._settle(self._execution['quiet_instructions'])
