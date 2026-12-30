"""Strict X-E4 walkthrough adapter using the XP4 capture path.

A stock inventory boots the installed update from the boot ROM with no button held.
An image inventory boots the way an X-E4 with the SD autostart installed does: block 0
is the builder's patched block, no boot button is held, and stage one loads the card's
ffboot.bin. The catalog CARD contact is driven present because the board's
startup word leaves the pin released. The still-capture profile already sets it.
"""
import hashlib
import json
from collections.abc import Mapping, Sequence
from dataclasses import replace
from pathlib import Path

from emulator.viewer.xe4_201.controls import Controls
from emulator.viewer.xe4_201.lens import Lens
from emulator.viewer.xe4_201.playback import Playback
from emulator.viewer.xe4_201.raw import RawCapture
from emulator.viewer.xt3_511.walkthrough import XT3Camera
from emulator.viewer.xt4_212.shooting import STILL_CAPTURE, Shooting, request_still_path
from tools import stock_facts

# Still-capture selections that leave one declared stand-in out, for a bring-up run that isolates which stand-in
# a lens-present boot depends on: the still-capture profile with `still_develop` or `storage_dma_linked` disabled.
STILL_CAPTURE_STAND_INS = tuple(dict(STILL_CAPTURE, **{stand_in: False})
                                for stand_in in ('still_develop', 'storage_dma_linked'))
# Board profile that selects the fitted stock lens link before boot. Only the stock lens and
# focus guides (through the stock runner, which sends it only to adapters that declare
# `LENS_LINK_PROFILE`) and the body's own card-run guides that declare `fitted_lens` select it;
# the default, still-capture and movie runs keep the lensless
# catalog board they had, so the capture-path regression recorded in `reference_profiles`
# cannot return through a shared boot or a resumed checkpoint.
STOCK_LENS = {'inputs': 'stock-lens'}


def fitted_lens(function):
    """Declare the fitted stock lens on a FujiMod card run of this body's guide (an X-E4 or X-S10 guide).

    The guide selects the adapter's `stock-lens` board profile itself, as a still-capture guide selects
    its input: the shared runner passes the profile and keys the guide's boot on it, so no other guide
    resumes a lens boot and no lens guide resumes a lensless one. Body-neutral guides keep `@stock_lens`."""
    function.walkthrough_board_profile = dict(STOCK_LENS)
    return function
MOVIE_RECORDING = Path(__file__).with_name('movie_recording.json')
MOVIE_MODE = Path(__file__).with_name('movie_mode.json')


def requests_stock_lens(board_profile):
    """Whether a board profile selects the fitted stock lens link."""
    return isinstance(board_profile, dict) and board_profile.get('inputs') == STOCK_LENS['inputs']


def still_capture_board(board, inputs, profile=None):
    """The still-capture board: the declared still path, and the still input routes added to the profile's.

    The X-T4 composes its still run on a board that already declares the shutter interrupt routes beside
    the lens-ready one, so its still block only selects the still data path. The X-E4 declares those shutter
    routes per firmware instead, and they are appended here: the profile's own routes (the mount's
    lens-ready line) stay, because replacing the list dropped them from every still run.

    A profile may leave one declared stand-in out (`still_develop`, `storage_dma_linked`), so a bring-up run
    can isolate which of them a lens-present boot depends on."""
    profile = STILL_CAPTURE if profile is None else profile
    if profile.get('still_develop', True):
        board['xp4_still_develop'] = inputs['still_develop']
    if profile.get('storage_dma_linked', True):
        board['xp4_storage_dma_linked'] = inputs['raw_conversion_dma']
    return shutter_routes(board, inputs)


def shutter_routes(board, inputs):
    """Add shutter inputs without losing the profile's lens-ready interrupt."""
    declared = inputs['gpio_interrupts']
    routes = board.setdefault('gpio_interrupts', {})
    known = routes.setdefault('routes', [])
    for route in declared['routes']:
        row = {key: route[key] for key in ('port', 'pin', 'line', 'active_high')}
        if row not in known:
            known.append(row)
    basis = declared.get('basis')
    if basis and basis.strip() not in (routes.get('basis') or ''):
        routes['basis'] = ' '.join(filter(None, ((routes.get('basis') or '').strip(), basis.strip())))
    return board


class GraphBoardSession:
    """The graph-board run loop under the guide API's `session`.

    The shared guides still ask a camera for `session.run({'limit': N})` and
    `session.sample(pixels)`, the native-menu session's interface. On an
    X-Processor 4 graph board the run loop is the adapter's own `_run`, which
    advances the board, records a scanned-out frame and records the starting
    poster; the state it reports is the same state the guide reads. The session
    exposes that call instead of a second execution path, so a guide that runs
    on both generation kinds sees one board and one recorder.
    """

    def __init__(self, camera):
        self.camera = camera

    @property
    def execution_error(self):
        """The board's execution failure in the session's shape (None when clear)."""
        failure = getattr(self.camera.board, 'failure', None)
        return None if failure is None else dict(exception_type='RuntimeError', message=str(failure))

    def run(self, options):
        """Advance by `options['limit']` instructions and report the camera state."""
        limit = options.get('limit')
        if type(limit) is not int or limit <= 0:
            raise ValueError('A graph-board session run needs a positive instruction limit')
        self.camera._run(limit)
        return self.camera.state()

    def sample(self, pixels=True):
        """Observe the current state without advancing execution."""
        return self.camera.state()


class XE4Camera(Controls, Playback, RawCapture, Shooting, Lens, XT3Camera):
    BODY = 'X-E4'
    SD_CARD_LOADER = 'flash'    # every run starts at the boot ROM, which refuses a full-firmware SD card
    CARD_FILES = {}  # no menu tree: the menu opens in the STOCK look
    # Shared guides name the native menu inputs ('q', 'ok', 'menu', 'play', 'up' …); this body's
    # catalog binds the located contacts under the X-T4 role names. These are the located debug
    # keys of the same contacts, so both spellings reach one scanner row.
    # `menu_ok` is the shared native-navigation name for the same contact `ok` and `menu` reach.
    INPUT_ALIASES = {'q': 'K_Q', 'ok': 'EXE_M', 'menu': 'EXE_M', 'menu_ok': 'EXE_M', 'play': 'K_PLAY',
                     'up': '8DIR_U', 'down': '8DIR_D', 'left': '8DIR_L', 'right': '8DIR_R'}
    STARTS = {'image': 'the FujiMod SD card image, loaded by the installed SD autostart',
              'stock': 'the X-E4 2.01 update'}
    # The XP4 port declares its target document beside the other hand-written AArch64 bodies;
    # the Focal page's row model and its `menu_layout` are the same X-Processor 4 sources, so
    # menu coverage and stock addresses read it unchanged.
    TARGET_DOCUMENT = True
    IMAGE_CLOCK_REQUIRED = False
    BOARD_PROFILES = (STILL_CAPTURE, *STILL_CAPTURE_STAND_INS, STOCK_LENS)
    # The lens-link profile the stock runner may select for this adapter's stock lens and
    # focus guides; adapters without it are never sent the profile.
    LENS_LINK_PROFILE = STOCK_LENS
    ticks_per_second = 1_000_000_000

    def __init__(self, inventory, output, *, catalog, card_files=None, board_profile=None,
                 settings_capture=None, coherent=None):
        self.check_options(board_profile, settings_capture)
        self._still_capture = request_still_path(board_profile)
        movie = not self._still_capture and inventory.manifest['mode'] == 'stock'
        if movie:
            self._install_movie_declaration(catalog)
            self._install_shutter_interrupts(catalog)
            self._install_movie_sensor_cadence(catalog)
        if requests_stock_lens(board_profile):
            if inventory.manifest['mode'] not in ('stock', 'image'):
                raise ValueError('The stock-lens board profile selects the fitted lens link on a stock or card run only')
            self._install_lens_link(catalog)
        if self._still_capture:
            from emulator.boards.profile import freeze, thaw
            profile = catalog.profile
            board = still_capture_board(thaw(profile.board), thaw(catalog.data['inputs']), board_profile)
            gpio = catalog.data['inputs'].get('gpio') or {}
            if gpio.get('levels') is not None:
                declared = board['gpio_input']
                declared['levels'] = [int(word) for word in gpio['levels']]
                if gpio.get('basis'):
                    declared['basis'] = gpio['basis']
            catalog.__dict__['profile'] = replace(profile, board=freeze(board))
        if movie or inventory.manifest['mode'] == 'image':
            self._drive_card_present(catalog)
        self.session = GraphBoardSession(self)
        super().__init__(inventory, output, catalog=catalog, card_files=card_files,
                         board_profile=board_profile, settings_capture=settings_capture,
                         coherent=coherent, movie=movie, movie_path=MOVIE_RECORDING)
        if self._still_capture:
            if board_profile.get('still_develop', True):
                self.fixtures.append(dict(description='Declared X-T4 still-develop stand-in for X-E4',
                                          limits=catalog.data['inputs']['still_develop']['basis']))
            if board_profile.get('storage_dma_linked', True):
                self.fixtures.append(dict(description='Declared RAW CONVERSION storage DMA',
                                          limits=catalog.data['inputs']['raw_conversion_dma']['basis']))
            gpio = catalog.data['inputs'].get('gpio') or {}
            if gpio.get('basis'):
                self.fixtures.append(dict(description='Declared X-E4 GPIO idle words',
                                          limits=gpio['basis']))
        self._stock_lens = requests_stock_lens(board_profile)

    def check(self, state):
        """The shared camera contract: a board failure or an execution error stops the guide."""
        if state.get('failure') or state.get('execution_error'):
            raise RuntimeError(str(state.get('failure') or state['execution_error']))
        return state

    def starts_from_rom(self, inventory):
        """Every X-E4 run starts at the boot ROM: stock loads the installed update, and a card start
        executes the SD autostart patch in block 0, whose stage one loads the card's ffboot.bin.

        The shared route start (the host expands a packed ffboot.bin and jumps to the X-T3 loader
        handoff) is not this body's: that handoff passes the X-T3 kernel entry, and an X-E4 kernel
        entry is another address. So a FujiMod card run boots the ROM and the autostart instead."""
        return True

    @staticmethod
    def _drive_card_present(catalog):
        """Drive the catalog CARD contact present on the profile the board is about to use.

        The startup word leaves that pin released. Stock then never mounts the slot, so a
        card image's settings are never read. Bodies with no catalog CARD predicate are unchanged.
        """
        from tools import firmware_registry as registry
        from tools.sd_boot.autostart_gates import card_present
        catalog.__dict__['profile'] = card_present(catalog.profile, registry.load(catalog.firmware_id))

    def _mapped_read(self, catalog):
        from tools.emulator.prepare.xp4_serial_flash import updater_mapped_read_gate
        declaration = json.loads(stock_facts.firmware_file(catalog.entry, 'updater-emulator.json').read_text())
        return updater_mapped_read_gate(declaration['mapped_read_states'])

    def rom_start(self, catalog, card_files):
        """Boot internal flash: the patched block and the card when FujiMod is installed, else the update alone."""
        from tools.emulator.prepare.xp4_rom_start import rom_start_options
        if self.card is None:
            if card_files:
                raise ValueError('A stock X-E4 start has no preboot SD card files')
            options = rom_start_options(catalog.firmware_id, None, sd_boot_buttons_held=False)
            options['serial_flash']['mapped_read'] = self._mapped_read(catalog)
            return (options, 'ROM start of the installed X-E4 update with no boot button held; '
                    'NOR read states include the declared X-E4 loader and application states. ')
        from tools.sd_boot import autostart_gates, xp4_sd_autostart
        firmware = catalog.firmware_id
        blocks = xp4_sd_autostart.build_blocks(firmware)
        stock = autostart_gates.new_board(firmware, None, buttons_held=False)
        try:
            flash = bytearray(stock.nor_medium())
        finally:
            stock.native.close()
        flash[:len(blocks.patched)] = blocks.patched
        options = rom_start_options(firmware, self.card.card, card_files, sd_boot_buttons_held=False)
        options['storage_image'] = bytes(flash)
        options['serial_flash']['mapped_read'] = self._mapped_read(catalog)
        return (options, 'ROM start with no boot button held: every core at the boot ROM reset vector, the internal '
                'flash holding the SD autostart patch in block 0, whose stage one loads the SD card\'s '
                'ffboot.bin. NOR read states include the declared X-E4 loader and application states. ')

    def _adc_key(self, name):
        """Drive a key at the midpoint of its located runtime calibration interval."""
        from tools import catalog_records
        directory, _ = catalog_records.firmware_records()[self.catalog.firmware_id]
        controls = json.loads((directory / 'control-ids.generated.json').read_text())
        rows = controls['inputs']
        matches = [row for row in rows if row.get('debug_key') == name
                   and (row.get('scanner') or {}).get('witness', {}).get('input_kind') == 'kind_1']
        if len(matches) != 1:
            raise ValueError(f'Expected one ADC scanner row for {name}')
        witness = matches[0]['scanner']['witness']
        location = self.catalog.configuration_location
        base = location['address']
        if location['kind'] == 'pointer':
            base = self.u32(base)
        low, high = (int.from_bytes(self.read(base + witness[key], 2), 'little')
                     for key in ('lower', 'upper'))
        if not 0 <= low < high <= 4095:
            raise ValueError(f'{name} has no valid runtime ADC interval')
        channel = witness['source']
        scanner = controls['scanner']
        reader = controls['input_readers']['scanner']
        stable = scanner['base'] + matches[0]['scanner']['index'] * scanner['stride'] + reader['stable_offset']
        index = None
        if self.guide is not None:
            index = self.guide.input(name, True, self._seconds())
        self.board.set_adc_input(channel, (low + high) // 2)
        try:
            self.wait_until(lambda: self.read(stable, 1)[0] == reader['pressed_value'],
                            f'{name} pressed', instruction_limit=500_000_000)
        finally:
            self.board.set_adc_input(channel, 4095)
            if self.guide is not None:
                self.guide.input(name, False, self._seconds())
        self.wait_until(lambda: self.read(stable, 1)[0] == reader['released_value'],
                        f'{name} released', instruction_limit=500_000_000)
        self._settle(self._execution['quiet_instructions'])
        return index

    def _gpio_key(self, name):
        """Press and release one declared GPIO key, holding it until the scanner reports the press.

        One execution step ends before the scanner samples the pad, so a single-step hold is released unseen.
        """
        pad = self.gpio.press(name) if self.gpio is not None else None
        if pad is None:
            raise ValueError(f'{name} is not a declared GPIO key')
        from tools import catalog_records
        directory, _ = catalog_records.firmware_records()[self.catalog.firmware_id]
        controls = json.loads((directory / 'control-ids.generated.json').read_text())
        rows = [row for row in controls['inputs'] if row.get('debug_key') == name
                and (row.get('scanner') or {}).get('witness', {}).get('input_kind') == 'kind_2']
        if len(rows) != 1:
            raise ValueError(f'Expected one GPIO scanner row for {name}')
        scanner = controls['scanner']
        reader = controls['input_readers']['scanner']
        stable = scanner['base'] + rows[0]['scanner']['index'] * scanner['stride'] + reader['stable_offset']
        index = None
        if self.guide is not None:
            index = self.guide.input(name, True, self._seconds())
        self.board.set_gpio_input(pad['port'], pad['pin'], pad['active'])
        try:
            self.wait_until(lambda: self.read(stable, 1)[0] == reader['pressed_value'],
                            f'{name} pressed', instruction_limit=500_000_000)
        finally:
            self.board.set_gpio_input(pad['port'], pad['pin'], pad['idle'])
            if self.guide is not None:
                self.guide.input(name, False, self._seconds())
        self.wait_until(lambda: self.read(stable, 1)[0] == reader['released_value'],
                        f'{name} released', instruction_limit=500_000_000)
        self._settle(self._execution['quiet_instructions'])
        return index

    def _input_kind(self, name):
        """The scanner kind of one debug key: kind_2 is a GPIO contact, kind_1 an ADC key."""
        from tools import catalog_records
        directory, _ = catalog_records.firmware_records()[self.catalog.firmware_id]
        controls = json.loads((directory / 'control-ids.generated.json').read_text())
        kinds = {(row.get('scanner') or {}).get('witness', {}).get('input_kind')
                 for row in controls['inputs'] if row.get('debug_key') == name
                 and (row.get('scanner') or {}).get('witness')}
        kinds.discard(None)
        if len(kinds) != 1:
            raise ValueError(f'Expected one scanner kind for {name}, found {sorted(kinds)}')
        return kinds.pop()

    def press(self, control, until=None, *, description=None, instruction_limit=None, navigation=False):
        """Press one bound key and hold it until the scanner samples it.

        A one-step hold is released before the scanner reads the pad, which is how Q opened the
        focus-area screen instead of the Q menu. GPIO and ADC keys both stay down until the
        scanner's stable byte shows the press, then release until it shows the release.

        `navigation` is the shared guide contract's flag for an input that moves the menu rather
        than operating it (a longer recorded hold on a body with native menu input). This body
        records it on the guide's action so a guide that asks for it keeps the same recording.
        """
        if getattr(self, 'guide', None) is not None:
            with self.guide.action(navigation=navigation):
                return self._press(control, until, description, instruction_limit)
        return self._press(control, until, description, instruction_limit)

    def _press(self, control, until, description, instruction_limit):
        bindings = self.catalog.data['inputs']['bindings']
        name = bindings.get(control, self.INPUT_ALIASES.get(control))
        if name is None:
            reason = self.unsupported(control)
            raise NotImplementedError(reason or f'No {self.BODY} input binding for {control}')
        before = None if until is False else (self.ui_word(), self.menu_open(), self.cursor_row())
        # The Focal page's rows are lib/menu items on this body too, so this press keeps
        # the shared observations the X-T3's press path makes: the page place before it,
        # the mod property call it makes, and the listed surface it opened.
        coverage = (getattr(self, 'menu_coverage', None)
                    if getattr(self, 'guide', None) is not None and not self._closed else None)
        place = coverage.observe() if coverage is not None else None
        watch = getattr(self, 'guide', None) is not None and getattr(self, 'mod_commits', None) is not None
        if watch:
            calls, count = len(self._commit_calls), self.u32(self.mod_commits.commits)
        kind = self._input_kind(name)
        if kind == 'kind_2':
            index = self._gpio_key(name)
        elif kind == 'kind_1':
            index = self._adc_key(name)
        else:
            raise NotImplementedError(f'{name} is not a declared X-E4 scanner key')
        if until is not False:
            if until is None:
                until = lambda: (self.ui_word(), self.menu_open(), self.cursor_row()) != before
            self.wait_until(until, description or f'the effect of {control}',
                            instruction_limit=instruction_limit)
            page = (self.ui_word(), self.menu_open()) != before[:2]
            self._settle(self._execution['page_quiet_instructions' if page else 'quiet_instructions'])
        if watch:
            self._record_mod_commit(index, self._commit_calls[calls:], count)
        if coverage is not None:
            coverage.record(place, index)

    def _focus_signature(self):
        from PIL import Image
        spec, frame = self._observation['focus_quick'], self._frame
        if frame is None or (frame['width'], frame['height']) != tuple(spec['frame']):
            raise ValueError('X-E4 focus observation requires the declared display frame')
        image = Image.frombytes('RGBA', (frame['width'], frame['height']), bytes(frame['rgba']))
        return hashlib.sha256(image.convert('RGB').crop(tuple(spec['box'])).tobytes()).hexdigest()

    # The X-E4 has no focus-mode selector lever: the stock focus mode is the Q menu
    # FOCUS MODE cell, in the firmware's cycle order. One front-dial step from AF-S reaches
    # MF and one step back reaches AF-C; each selection is checked against its recorded
    # Q-menu crop (`observation.focus_quick`).
    FOCUS_CYCLE = ('afc', 'afs', 'mf')
    # The Q menu is a grid of four columns and three rows. The FOCUS MODE cell is cell 9
    # (row 2, column 1): DOWN, DOWN, RIGHT from the cursor's boot position, cell 0. The Q
    # menu reopens on the cell confirmed last, so each selection navigates from the
    # firmware's own cursor (`observation.menu_cursor_row`).
    Q_COLUMNS, Q_ROWS, FOCUS_CELL = 4, 3, 9

    def focus_modes(self):
        """The focus modes this adapter selects natively, through the Q menu: MF, then AF-S.

        MF comes first so the run ends in AF-S with the lens where the MF selection left it. In
        the opposite order (strict probe, 2026-12-19) the first AF-S confirmation was followed
        by a stock AF that left the lens in focus (3620 to 1042, result OK), and the guide's
        own half press, starting on the in-focus position, then ended NG."""
        return ['mf', 'afs']

    def _wait_focus_signature(self, mode):
        """Wait until the scanned-out Q-menu frame shows `mode` selected (a frame may lag the key)."""
        expected = self._observation['focus_quick'].get(f'{mode}_sha256')
        if expected is None:
            raise RuntimeError(f'X-E4 Q menu focus selection {mode} has no recorded crop')

        def shown():
            try:
                return self._focus_signature() == expected
            except ValueError:
                return False
        try:
            self.wait_until(shown, f'the {mode.upper()} focus selection', instruction_limit=500_000_000)
        except TimeoutError as error:
            raise RuntimeError(f'X-E4 Q menu did not show the expected {mode.upper()} focus selection') from error

    def _open_q_menu(self):
        """Open the Q menu, confirmed by the firmware's menu flag; a press the UI was too busy to
        take is pressed once more (the scanner edge alone does not open it)."""
        for _attempt in range(2):
            self._gpio_key('K_Q')
            try:
                self.wait_until(self.menu_open, 'the Q menu to open', instruction_limit=2_000_000_000)
                return
            except TimeoutError:
                continue
        raise RuntimeError(f'X-E4 Q menu did not open (mode {self.mode()}, ui {hex(self.ui_word())}, '
                           f'menu_open {self.menu_open()}, frame {self.frame_sequence()})')

    def _goto_focus_cell(self):
        """Move the Q-menu cursor to the FOCUS MODE cell from wherever the firmware left it."""
        row, column = divmod(self.FOCUS_CELL, self.Q_COLUMNS)
        for _move in range(self.Q_ROWS + self.Q_COLUMNS):
            here, there = divmod(self.cursor_row(), self.Q_COLUMNS)
            if (here, there) == (row, column):
                return
            if here != row:
                self._adc_key('8DIR_D' if row > here else '8DIR_U')
            else:
                self._adc_key('8DIR_R' if column > there else '8DIR_L')
        raise RuntimeError(f'X-E4 Q menu cursor did not reach the FOCUS MODE cell (cursor {self.cursor_row()})')

    def set_focus_mode(self, mode):
        """Select `mode` in the Q menu FOCUS MODE cell and confirm it, back on the REC screen.

        After a confirmed selection the REC screen holds the focus lock and the Q key does not
        open the menu; a half press and release drops it first (2026-12-16 lens-fitted trial:
        AF-S, AF-C, MF and AF-S again in one boot). A mode already selected is left as it is."""
        if mode not in self.FOCUS_CYCLE:
            raise ValueError('Unsupported focus mode: ' + str(mode))
        current = getattr(self, '_focus_mode', None)
        if current == mode:
            return
        if current is not None:
            pad, _index = self._hold('shutter_half', 50_000_000)
            self._release('shutter_half', pad)
            self._settle(self._execution['quiet_instructions'])
        self._open_q_menu()
        self._goto_focus_cell()
        current = current or 'afs'
        self._wait_focus_signature(current)
        cycle = len(self.FOCUS_CYCLE)
        steps = (self.FOCUS_CYCLE.index(mode) - self.FOCUS_CYCLE.index(current)) % cycle
        if steps > cycle // 2:
            steps -= cycle
        if steps:
            self.turn_dial('front_command_dial', steps)
        self._wait_focus_signature(mode)
        before = self.frame_sequence()
        self._adc_key('EXE_M')

        def back_in_record():
            # The REC scan-out is 900x714, not the Q menu's 900x600, so the return is the
            # record mode with the menu closed on a new frame, not a Q-menu crop.
            return (self.mode() == self.catalog.modes['record'] and not self.menu_open()
                    and self.frame_sequence() != before)
        try:
            self.wait_until(back_in_record, 'the REC screen after the focus selection',
                            instruction_limit=500_000_000)
        except TimeoutError as error:
            raise RuntimeError(f'X-E4 did not return to the REC screen after selecting {mode} focus '
                               f'(mode {self.mode()}, ui {hex(self.ui_word())}, '
                               f'menu_open {self.menu_open()})') from error
        self._focus_mode = mode

    def half_press_shutter(self):
        """Hold S1 for the stock AF timeout (lens.json `af_result.timeout_seconds`), then release.

        The stock AF runs while S1 is held; the result byte is read by the guide afterwards."""
        timeout = self._lens_facts()['af_result']['timeout_seconds']
        half, index = self._hold('shutter_half', round(timeout * 1e9))
        self._release('shutter_half', half)
        self._settle(self._execution['quiet_instructions'])
        return index

    def _show_stock_lens_scene(self, scene):
        """Show the declared stock-lens picture (`inputs.stock_lens_scene`) on this board.

        The picture and where it is in focus are options of the board, not of a checkpoint, as on
        the XP5 walkthrough boards (`emulator.viewer.xp5.boot.apply_picture`). The XP4 board's focus
        statistics measure that picture blurred by the fitted lens's focus position, so the stock AF
        has a contrast peak to find; a run without the declaration keeps the flat scene."""
        if scene is None:
            return
        native = self.board.native
        native.set_scene_picture(scene['picture'])
        native.set_scene_focus(scene['picture_focus'])
        self.fixtures.append(dict(description='Declared stock-lens scene', picture=scene['picture'],
                                  picture_focus=scene['picture_focus'], limits=scene['basis']))

    def _install_lens_link(self, catalog):
        """Declare the fitted lens link the X-E4 catalog profile lacks, derived from the catalog.

        The X-Processor 4 SOC catalog does declare the mount's controller (`spi0` at 0xfff32000 in
        `fujimod/catalog/soc/xp4/blocks/spi0.json`), and the X-E4 body catalog declares the mount, its
        pads and the fitted XF16-80mmF4 R OIS WR part. The default catalog profile still carries no
        `xp4_lens_link` for this body: `XP4_LENS_BODIES` in `reference_profiles` deliberately excludes
        `xe4`, because attaching the mount to every board regressed the still-capture path (see that
        constant). So this adapter derives the link from the catalog for this catalog instance alone
        (`xp4_lens_link_for_firmware`, the same derivation `resolve_parts` applies to a listed body),
        and only for a run that selected the `stock-lens` board profile: the stock lens and focus
        guides declare it with `@stock_lens` and a card-run guide with `fitted_lens`, while the default,
        still-capture and movie runs keep the lensless board they had. Nothing is declared globally.
        """
        from emulator.boards.profile import freeze, thaw
        from tools.emulator.prepare.reference_profiles import xp4_lens_link_for_firmware
        profile = catalog.profile
        board = thaw(profile.board)
        if 'xp4_lens_link' not in board:
            link = xp4_lens_link_for_firmware(catalog.firmware_id)
            if link is None:
                raise ValueError(f'{self.BODY} catalog declares no XP4 lens mount to derive the lens link from')
            board['xp4_lens_link'] = link
            catalog.__dict__['profile'] = replace(profile, board=freeze(board))

    def _install_movie_sensor_cadence(self, catalog):
        """Declare the movie sensor cadence on this catalog instance's board.

        The catalog's declared X-E4 sensor timing (a 4,000,000-tick period with a 10,000-tick
        active span) is a boot-discovery stand-in. Stock movie recording programs its FHD
        59.94p readout against the sensor frame clock, and with the stand-in cadence the
        sound channels complete their first blocks and are never resubmitted, so the recorder
        never writes the movie file. The declared cadence (`movie_sensor_cadence` in
        `movie_mode.json`) follows the sibling X-Processor 4 bodies: one 1001/60000 s frame
        at the 54 MHz tick is 900900 ticks, with half of it active, as the X-T30 and X-S10
        catalogs declare. The active span is not measured on X-E4.
        """
        from emulator.boards.profile import freeze, thaw
        declaration = json.loads(MOVIE_MODE.read_text())
        cadence = declaration.get('movie_sensor_cadence')
        if not isinstance(cadence, dict):
            raise NotImplementedError(f'No {self.BODY} movie sensor cadence declaration')
        profile = catalog.profile
        board = thaw(profile.board)
        board['sensor_input'].update(
            {key: cadence[key] for key in ('frame_period_ticks', 'frame_active_ticks')})
        catalog.__dict__['profile'] = replace(profile, board=freeze(board))

    def _install_shutter_interrupts(self, catalog):
        """Route the located S1 and S2 contacts to the declared GPIO interrupt lines.

        The scanner's poll commits a kind-4 row only when its stable byte is already 1
        (reader at the row + 0x19). That byte is set from the shutter interrupt, which the
        still-capture runs already install. A movie run without the route leaves the byte 0
        while the pin is held, so the scanner reports the shutter released and the encoder
        is never programmed.
        """
        from emulator.boards.profile import freeze, thaw
        profile = catalog.profile
        board = thaw(profile.board)
        shutter_routes(board, thaw(catalog.data['inputs']))
        catalog.__dict__['profile'] = replace(profile, board=freeze(board))

    def _install_movie_declaration(self, catalog):
        """Add the located DRIVE pad and record-mode byte to this catalog instance.

        Both stay out of walkthrough.json: that file is an input hash of the stock records already
        recorded, and the DRIVE contact is the catalog GPIO the GPIO basis already describes.
        """
        from emulator.boards.profile import freeze, thaw
        data = thaw(catalog.data)
        gpio = data['inputs']['gpio']
        if not any(pin.get('debug_key') == 'DRIVE' for pin in gpio['pins']):
            if (gpio['levels'][7] >> 7) & 1 != 1:
                raise ValueError('The declared GPIO levels hold DRIVE at reset')
            gpio['pins'].append(dict(port=7, pin=7, active_level=False, idle=1, debug_key='DRIVE'))
        data['observation']['record_mode'] = json.loads(MOVIE_MODE.read_text())
        catalog.__dict__['data'] = freeze(data)

    def start_scene(self):
        """Still capture names its sensor scene; a stock-lens run shows the declared stock-lens scene;
        a movie run has none (flat grey encoder pictures).

        The stock-lens scene is shown only when a guide asks for its scene (the focus guide does,
        the lens guide does not): with the scene in view, the lens guide's aperture half press in
        AF-S focuses the lens, and its focus half press then starts in focus and commands no drive."""
        if self._still_capture:
            return Shooting.start_scene(self)
        if getattr(self, '_stock_lens', False):
            return self._show_stock_lens_scene(self.catalog.data['inputs'].get('stock_lens_scene'))
        XT3Camera.start_scene(self)

    def _movie_mode(self):
        located = self._observation.get('record_mode')
        menu = located.get('drive_menu') if isinstance(located, Mapping) else None
        keys = menu.get('keys') if isinstance(menu, Mapping) else None
        confirm = menu.get('confirm') if isinstance(menu, Mapping) else None
        if (not isinstance(located, Mapping) or type(located.get('address')) is not int
                or type(located.get('movie')) is not int or not isinstance(located.get('basis'), str)
                or not located['basis'].strip() or not isinstance(menu, Mapping)
                or not isinstance(menu.get('button'), str) or not menu['button']
                or isinstance(keys, (str, bytes)) or not isinstance(keys, Sequence)
                or any(not isinstance(key, str) or not key for key in keys)
                or (confirm is not None and (not isinstance(confirm, str) or not confirm))):
            raise NotImplementedError(f'No {self.BODY} movie record mode declaration')
        return located

    def _press_debug_key(self, name):
        kind = self._input_kind(name)
        if kind == 'kind_2':
            self._gpio_key(name)
        elif kind == 'kind_1':
            self._adc_key(name)
        else:
            raise NotImplementedError(f'{name} is not a declared X-E4 scanner key')

    def _enter_movie_record_mode(self):
        """Open the DRIVE menu and follow its declared keys until the record-mode byte is movie.

        The X-E4 has no still/movie dial. The byte is the firmware's own eRecordMode value; a key
        that does not move it is not treated as success.
        """
        located = self._movie_mode()
        menu = located['drive_menu']
        if self.record_mode() == located['movie'] and self.menu_open() == 0:
            return
        self._press_debug_key(menu['button'])
        if self.record_mode() != located['movie']:
            for key in menu['keys']:
                self._press_debug_key(key)
                if self.record_mode() == located['movie']:
                    break
        if menu.get('confirm'):
            self._press_debug_key(menu['confirm'])
        self.wait_until(lambda: self.record_mode() == located['movie'] and self.menu_open() == 0,
                        'stock movie record mode', seconds=5)

    def take_movie(self, seconds=1):
        """DRIVE menu to movie, a shutter press to start, `seconds` of presentation time, a shutter press
        to stop, then one new complete movie file on the SD card.

        The encoder is this body's movie declaration (`movie_recording.json`), loaded on stock runs without a still profile.
        """
        from fujimod._native.emulator import NativeError
        from emulator.viewer.xp5.walkthrough import movie_summary
        if not seconds > 0:
            raise ValueError('A movie requires a positive duration')
        if self.movie_recording is None:
            raise NotImplementedError(f'The {self.BODY} board declares no movie encoder')
        self._enter_movie_record_mode()
        located = self._movie_mode()
        self._settle(self._execution['page_quiet_instructions'])
        entered = dict(ui_word=hex(self.ui_word()), record_mode=self.record_mode(),
                       drive_menu=dict(button=located['drive_menu']['button'],
                                       keys=list(located['drive_menu']['keys']),
                                       confirm=located['drive_menu'].get('confirm')),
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
