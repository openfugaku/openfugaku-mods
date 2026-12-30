"""Strict X-S10 3.11 walkthrough adapter on the XP4 graph board.

The X-S10 runs the X-E4 adapter's mechanisms (`emulator.viewer.xe4_201.walkthrough`): a stock
inventory boots the installed update from the boot ROM with no button held, keys are held until
the firmware's own scanner stable byte shows each edge, and still capture uses the declared
still-develop stand-in. What differs is declared here or in `firmware/x-s10/3.11/walkthrough.json`:

- The ROM start uses the shared XP4 serial-flash gate: the X-S10 has no updater emulator
  declaration of its own, and the SD boot check boots with the shared gate.
- Control rows come from the resolved catalog control IDs, which join `control-links.json`
  (the X-S10's generated control-id rows name no control or electrical kind by themselves).
- The default and still-capture runs model no lens (the catalog board). The stock lens and focus
  guides (`@stock_lens`) and card-run guides that declare `fitted_lens` select the `stock-lens`
  profile, which fits the catalog's XF16-80 on the X-mount lens link for that run
  alone, as on the X-E4; the stock lens addresses are `lens.json`
  (`tools.bringup.locators.xe4_lens xs10-311`).
- The catalog body declares nothing plugged into the MIC/REMOTE jack. If the jack reads a plugged
  device (a remote release, with the stock setting at REMOTE), entering the movie position shows the
  stock CHECK MIC/REMOTE RELEASE SETTING guide; a mode dial turn that finds it open presses BACK,
  the guide's own SKIP key.
- Stock IS MODE (`observation.ibis`) runs the shared XP4 stabilizer-link check
  (`emulator.viewer.xt4_212.stabilizer`): the menu walk is SHOOTING SETTING > IS MODE at the
  still mode-dial position (the row is greyed in AUTO), and what is observed is the mode the camera
  commands over the stabilizer link, not a stage position.
- A stock run without the still path declares the movie recording devices
  (`movie_recording.json`), as the X-E4 does: the mode dial's movie position starts the
  movie live view, whose sound DMA the catalog graph does not declare. A card run declares them
  when its guide selects the shared movie-recording inputs
  (`tools.walkthroughs.fixtures.movie_recording_inputs`), for a mod's movie menu or movie path.
- Open or closed is the menu flag (`menu_open`, observation `menu_open`), not the open-table word
  (`menu_node`, what `StockMenu.node()` reads). The word keeps its last table after DISP/BACK
  closes a menu or popup, so `node() != 0` holds at once and `node() == 0` never comes back. In a
  popup it follows the highlighted row's option table: a DRIVE tap reads 0x01500770, the option
  table of DRV_TBL (0x015011d8) row 0, and the BKT row reads 0x015008a8 (emulator, 2026-12-20). A
  guide waits for `menu_open() == 1` to see a popup open, `menu_open() == 0` to see it close, and
  reads the word only for which table is showing while the flag is 1.
"""
import json
from dataclasses import dataclass, fields
from pathlib import Path

from emulator.viewer.xe4_201.walkthrough import (STOCK_LENS, GraphBoardSession, XE4Camera, requests_stock_lens,
                                                 still_capture_board)
from emulator.viewer.xt3_511.card import CardBuild
from emulator.viewer.xt3_511.walkthrough import XT3Camera
from emulator.viewer.xt4_212.stabilizer import StabilizerLinkIbis
from emulator.viewer.xt4_212.shooting import STILL_CAPTURE, request_still_path

MOVIE_RECORDING = Path(__file__).with_name('movie_recording.json')
# The shared board profile a guide selects with tools.walkthroughs.fixtures.movie_recording_inputs.
MOVIE_RECORDING_INPUTS = {'inputs': 'movie-recording'}
LENS = Path(__file__).with_name('lens.json')
# A focus step of the stock AF was over at the next look, 0.1 s later; ten looks are one second.
LENS_STEP_SECONDS, LENS_STEP_LOOKS = 0.1, 10
AF_SUBJECT_PATH = Path(__file__).with_name('af_subject.json')
# Screen box of the stock CHECK MIC/REMOTE RELEASE SETTING guide (left, top, right, bottom; 720x480 screen).
MIC_REMOTE_GUIDE_BOX = (130, 240, 590, 325)
# The LCD layouts DISP/BACK steps through in REC, an upper bound for cycling back to the information display.
DISPLAY_LAYOUTS = 4
# All cores' instructions between a closed menu and the movie dial. A drawn REC screen comes too early: a dial turned
# 20 M instructions or less after it left the movie start hanging, one 60 M after it did not
# (ledger: xs10-311:movie-start-after-menu).
MOVIE_DIAL_SETTLE = 400_000_000


class SdBootV1Card(CardBuild):
    """A FujiMod card whose ffinit.bin loads the full RAM image in its ffboot.bin: the boot ROM reads it from the
    emulated SD card (`rom`), as on the camera. `CardBuild` starts only a flash-loader card from the ROM."""

    @property
    def start_mode(self):
        return 'rom'


class XS10Camera(StabilizerLinkIbis, XE4Camera):
    BODY = 'X-S10'
    SD_CARD_LOADER = 'full'     # its flash-loader record names the full-firmware SD card as the default
    STARTS = {'image': 'the FujiMod SD card image, loaded by the boot ROM with the SD boot buttons held',
              'stock': 'the X-S10 3.11 update'}
    BOARD_PROFILES = (STILL_CAPTURE, STOCK_LENS, MOVIE_RECORDING_INPUTS)
    # Dynarmic from the ROM: registers, instruction counts, ticks and files equal Unicorn's on the guides compared
    # (ledger B-xp4-rom-thumb-dynarmic). 32 MB of translated code per core keeps a run below Unicorn's memory.
    ROM_START_CPU_BACKEND = 'dynarmic'
    TRANSLATED_CODE_MEGABYTES = 32
    # The stock lens and focus guides fit the catalog's lens through this profile; other runs stay lensless.
    LENS_LINK_PROFILE = STOCK_LENS
    AF_SUBJECT = json.loads(AF_SUBJECT_PATH.read_text())

    def __init__(self, inventory, output, *, catalog, card_files=None, board_profile=None,
                 settings_capture=None, coherent=None):
        self.check_options(board_profile, settings_capture)
        self._still_capture = request_still_path(board_profile)
        if self._still_capture:
            from dataclasses import replace
            from emulator.boards.profile import freeze, thaw
            profile = catalog.profile
            board = still_capture_board(thaw(profile.board), thaw(catalog.data['inputs']), board_profile)
            catalog.__dict__['profile'] = replace(profile, board=freeze(board))
        if requests_stock_lens(board_profile):
            if inventory.manifest['mode'] not in ('stock', 'image'):
                raise ValueError('The stock-lens board profile selects the fitted lens link on a stock or card run only')
            self._install_lens_link(catalog)
        if inventory.manifest['mode'] == 'image':
            self._drive_card_present(catalog)
            if isinstance(inventory, CardBuild) and (inventory.card / 'ffinit.bin').is_file():
                inventory = SdBootV1Card(**{field.name: getattr(inventory, field.name) for field in fields(inventory)})
        # A stock run declares the movie recording devices, and so does a card run that records movies or has the fitted
        # lens: its AF-S confirmation plays the beep through the sound DMA (channel 7, to 0xfff4f004), which the catalog
        # graph does not declare. Any other card run keeps the catalog graph.
        movie = not self._still_capture and (inventory.manifest['mode'] == 'stock'
                                             or board_profile == MOVIE_RECORDING_INPUTS
                                             or requests_stock_lens(board_profile))
        self.session = GraphBoardSession(self)
        XT3Camera.__init__(self, inventory, output, catalog=catalog, card_files=card_files,
                           board_profile=board_profile, settings_capture=settings_capture,
                           coherent=coherent, movie=movie, movie_path=MOVIE_RECORDING)
        if self._still_capture:
            self.fixtures.append(dict(description='Declared X-T4 still-develop stand-in for X-S10',
                                      limits=catalog.data['inputs']['still_develop']['basis']))
            self.fixtures.append(dict(description='Declared RAW CONVERSION storage DMA',
                                      limits=catalog.data['inputs']['raw_conversion_dma']['basis']))
        if requests_stock_lens(board_profile):
            self._show_stock_lens_scene(catalog.data['inputs'].get('stock_lens_scene'))
        gpio = catalog.data['inputs'].get('gpio') or {}
        if gpio.get('basis'):
            self.fixtures.append(dict(description='Declared X-S10 GPIO keys', limits=gpio['basis']))

    def _show_stock_lens_scene(self, scene):
        """Show the declared stock-lens picture (`inputs.stock_lens_scene`) on this board.

        The picture and where it is in focus are options of the board, not of a checkpoint, as on
        the XP5 walkthrough boards (`emulator.viewer.xp5.boot.apply_picture`). The XP4 board's focus
        statistics measure that picture blurred by the fitted lens's focus position, so the stock AF
        has a contrast peak to find; a run without the declaration keeps the flat scene."""
        self._stock_lens_scene = scene
        if scene is None:
            return
        native = self.board.native
        native.set_scene_picture(scene['picture'])
        native.set_scene_focus(scene['picture_focus'])
        self.fixtures.append(dict(
            description='Declared stock-lens scene', picture=scene['picture'],
            picture_focus=scene['picture_focus'], limits=scene['basis']))

    def _move_subject(self, picture_focus):
        """Move the stock-lens picture's focus position for the lens guide's AF check, or put it back."""
        scene = getattr(self, '_stock_lens_scene', None)
        if scene is None:
            raise RuntimeError('The X-S10 AF subject moves the stock-lens scene, and this run shows none')
        self.board.native.set_scene_focus(scene['picture_focus'] if picture_focus is None else picture_focus)

    def start_recording(self, guide):
        """The inherited recording start; a card build's lib/menu rows live in the stock menu here (no Focal
        page), so their coverage is the stock menu observer's."""
        super().start_recording(guide)
        if self.menu_coverage is None and guide is not None:
            from .stock_coverage import StockMenuCoverage
            self.menu_coverage = StockMenuCoverage.for_camera(self)

    def return_to_shooting(self, *, fresh_frame=False):
        """Leave playback or a menu as the X-E4 adapter does, then bring the shooting information back.

        DISP/BACK in REC steps the X-S10's LCD display through its layouts, and one press from the boot
        layout is the information-off layout: live view and the touch-shot button only, which is still the
        REC screen but not a drawn one (`_drawn` needs an information overlay). The stock control-input
        check presses DISP/BACK once, so a later return to shooting cycles DISP/BACK, as a photographer
        would, until the overlay is back (at most `DISPLAY_LAYOUTS` presses)."""
        record = self.catalog.modes['record']
        try:
            return super().return_to_shooting(fresh_frame=fresh_frame)
        except TimeoutError:
            if self.mode() != record or self._drawn():
                raise
        for _ in range(DISPLAY_LAYOUTS):
            prior = self.frame_sequence()
            self.press('back', until=False)
            try:
                self.wait_until(lambda: self.mode() == record and self.frame_sequence() != prior and self._drawn(),
                                'the REC information display', seconds=2)
                return
            except TimeoutError:
                continue
        raise TimeoutError(f'{self.BODY} DISP/BACK did not bring back the REC information display: {self.state()}')

    def _lens_facts(self):
        """The X-S10 3.11 stock lens addresses (`lens.json`), not the X-E4 ones the inherited mixin reads."""
        import json
        if getattr(self, '_lens_located', None) is None:
            self._lens_located = json.loads(LENS.read_text())
        return self._lens_located

    def observe_lens(self):
        """The lens record once no focus step is in flight.

        The camera's AF moves the lens in short steps on the stock-lens scene, without a key pressed, and one look
        can fall inside a step. Looks again until the step has ended; the last look is returned as it is, so a lens
        that never comes to rest, or does not answer, still reads as not initialized."""
        shown = super().observe_lens()
        for _ in range(LENS_STEP_LOOKS):
            if shown['initialized'] or not shown['present']:
                break
            self._run_for(round(LENS_STEP_SECONDS * 1e9))
            shown = super().observe_lens()
        return shown

    def starts_from_rom(self, inventory):
        """A card image starts at the boot ROM, which loads the card's first stage (`rom_start`). A stock
        inventory starts from the catalog graph's loader handoff, the start the strict REC and menu stages
        use: the ROM start's stock loader reads the NOR aperture in a controller state (control 0x800000c9,
        clock 0x0a0220ec, mode 0x00101003, sample 1) the shared gate does not declare, and the X-S10 has no
        measured read states of its own."""
        return self.card is not None

    def rom_start(self, catalog, card_files):
        """A FujiMod card boots as SD boot v1 does on the camera: the SD boot buttons held at power-on, so the
        boot ROM reads the card's ffinit.bin, which trains DRAM and loads its ffboot.bin: the flash loader with
        the mods, or the full RAM image (`xp4_mods card --loader full`), as on the recorded
        `sd-boot-v1-stock-boots-in-emulator` card. The X-E4's start through an SD autostart patch is not used.
        A stock run starts as the X-E4's does."""
        if self.card is None:
            return super().rom_start(catalog, card_files)
        from tools.emulator.prepare import xp4_rom_start
        card = self.card.card
        manifest = xp4_rom_start.card_manifest(card) or {}
        if manifest.get('firmware_id') != catalog.firmware_id:
            raise ValueError(f"Card is for {manifest.get('firmware_id')}, not {catalog.firmware_id}")
        files = xp4_rom_start.card_files(card, card_files)
        if {name for name, _ in files} & set(xp4_rom_start.RESERVED) != set(xp4_rom_start.RESERVED):
            raise ValueError('An SD boot v1 start needs the card\'s ffinit.bin and ffboot.bin')
        # The serial NOR keeps its default model with mapped reads unconditioned, as in the recorded SD boot v1
        # stage (`tools/verify_sd_boot_v1_xp4_emulator.py --loader full`): the firmware runs from the card's
        # image, and the X-S10 declares no measured read states for the shared gate.
        options = dict(rom_boot=dict(rom=xp4_rom_start.boot_rom(catalog.firmware_id), card_files=files,
                                     **xp4_rom_start.board_inputs(catalog.firmware_id)))
        return (options, 'ROM start with the SD boot buttons held: every core at the boot ROM reset vector, the '
                'ROM reading the SD card\'s ffinit.bin, which loads the full RAM image in its ffboot.bin (SD boot v1). '
                'Serial NOR mapped reads are not gated. ')

    def _mapped_read(self, catalog):
        """The shared XP4 serial-flash gate: the X-S10 declares no updater read states."""
        from tools.emulator.prepare.xp4_serial_flash import mapped_read_gate
        return mapped_read_gate()

    # Stock menu walking

    def _menu(self):
        """The declared stock menu map (walkthrough.json `observation.menu`)."""
        menu = self._observation.get('menu')
        if menu is None:
            raise NotImplementedError(f'No {self.BODY} stock menu declaration')
        return menu

    def _menu_key(self, key):
        """One focus-stick or MENU/OK press, then the declared gap: a key that arrives while the
        stock UI still finishes the previous one is dropped (the menu stage's 1 s ff80 key gap)."""
        self._press_debug_key(key)
        self._run_for(self._menu()['key_gap_instructions'])

    def _menu_place(self):
        return self.u32(self._observation['menu_node']), self.cursor_row()

    def _menu_cursor(self, row, description):
        """Move the open list's cursor to `row` with UP/DOWN, checking every press moved it."""
        for _ in range(16):
            current = self.cursor_row()
            if current == row:
                return
            self._menu_key('8DIR_D' if current < row else '8DIR_U')
            if self.cursor_row() == current:
                raise RuntimeError(f'{self.BODY} menu cursor did not move toward {description}: {self.state()}')
        raise RuntimeError(f'{self.BODY} menu cursor never reached {description}: {self.state()}')

    def _menu_enter(self, description):
        before = self._menu_place()
        self._menu_key('8DIR_R')
        if self._menu_place()[0] == before[0]:
            raise RuntimeError(f'{self.BODY} RIGHT did not open {description}: {self.state()}')

    def _menu_open_tab(self, tab):
        """Open the stock menu (MENU/OK) and select one tab in the tab column."""
        menu = self._menu()
        if not self.menu_open():
            self._menu_key('EXE_M')
            self.wait_until(self.menu_open, 'the stock menu', seconds=3)
        for _ in range(4):
            if self._menu_place()[0] == menu['tab_node']:
                break
            self._menu_key('8DIR_L')
        if self._menu_place()[0] != menu['tab_node']:
            raise RuntimeError(f'{self.BODY} LEFT never reached the menu tab column: {self.state()}')
        self._menu_cursor(menu['tabs'][tab], f'the {tab} tab')
        # Entering SET UP changes the UI mode word; the stock UI drops keys while it settles.
        self._settle(self._execution['page_quiet_instructions'])

    def _menu_close(self):
        record = self.catalog.modes['record']
        for _ in range(6):
            if not self.menu_open() and self.mode() == record:
                break
            self._menu_key('DISP_B')
        self.wait_until(lambda: not self.menu_open() and self.mode() == record and self._drawn(),
                        'a drawn REC screen after the menu', seconds=5)

    def _menu_choose(self, setting, value, *, reopen=True):
        """Select one declared option of a stock menu row, then confirm it by reopening the row:
        its option list opens with the cursor on the current value. A caller that reads the stored
        value itself passes `reopen=False` and saves the two extra keys. With Focalized UI linked,
        MENU/OK opens the Focal page instead, and the same row is chosen there (`_focal_choose`)."""
        declared = self._menu()['settings'][setting]
        option = declared['options'][value]
        if self._focal_menu():
            return self._focal_choose(setting, value)
        self._menu_open_tab(declared['tab'])
        self._menu_enter(f'the {declared["tab"]} page')
        for row in declared.get('path', ()):
            self._menu_cursor(row, f'{setting} path row {row}')
            self._menu_enter(f'{setting} submenu')
        self._menu_cursor(declared['row'], setting)
        page = self._menu_place()
        self._menu_enter(f'the {setting} options')
        self._menu_cursor(option, f'{setting} {value}')
        self._menu_key('EXE_M')
        self.wait_until(lambda: self._menu_place() == page, f'{setting} {value} committed', seconds=3)
        if reopen:
            self._menu_enter(f'the {setting} options again')
            shown = self.cursor_row()
            if shown != option:
                raise RuntimeError(f'{self.BODY} {setting} reopened on option {shown}, not {value} ({option})')
            self._menu_key('DISP_B')
            self.wait_until(lambda: self._menu_place() == page, f'the {setting} row', seconds=3)
        self._menu_close()
        if self.guide is not None:
            self.guide.report.setdefault('stock_settings', []).append(dict(
                setting=setting, value=value, option_row=option, instructions=self.board.instructions))

    def apply_menu_choice(self, guide, item, index, label, **steps):
        """One choice of a declared lib/menu value row, for the shared walkthrough helpers
        (`tools.walkthroughs.framing.outcomes.apply_menu_choice`): the X-S10 catalog decodes no stock
        menus, and its lib/menu rows live in the stock menu tables. With Focalized UI linked MENU/OK
        opens the Focal page, which lists those tables (`focal_nav.apply_menu_choice`); otherwise the
        X-Processor 4 stock menu adapter walks them with the keypad."""
        if self._focal_menu():
            from emulator.viewer.xs10_311 import focal_nav as nav
            nav.apply_menu_choice(self, guide, item, index, label, **steps)
            self._wait_focal_closed()
            return
        from emulator.viewer.xt4_212.stock_menu import apply_menu_choice
        return apply_menu_choice(self, guide, item, index, label, **steps)

    def _focal_menu(self):
        """Whether the build links Focalized UI: MENU/OK then opens its Focal page, not the stock menu."""
        return getattr(self, 'focalized_ui_menu', None) is not None

    def _wait_focal_closed(self):
        """The shooting screen is drawn again after the Focal page closed."""
        record = self.catalog.modes['record']
        self.wait_until(lambda: not self.menu_open() and self.mode() == record and self._drawn(),
                        'a drawn REC screen after the Focal page', seconds=5)

    def _focal_choose(self, setting, value):
        """The declared row through the Focal page, by the page's own captions (`observation.menu.settings.<setting>
        .focal`): MENU/OK, the tab on the rail, each group of the path, the row's picker and the option's caption,
        then BACK to the shooting screen. Native inputs only, as on the stock menu. The page re-reads the row from
        stock after the picker applies, so the row showing the caption confirms the stored value."""
        from emulator.viewer.xs10_311 import focal_nav as nav
        focal = self._menu()['settings'][setting]['focal']
        caption = focal['options'][value]
        nav.open_page(self)
        nav.rail_to(self, nav.tab_index(self, focal['tab']))
        for group in focal.get('path', ()):
            nav.enter_group(self, group)
        nav.set_row(self, focal['row'], caption)
        nav.close_page(self)
        self._wait_focal_closed()
        if self.guide is not None:
            self.guide.report.setdefault('stock_settings', []).append(dict(
                setting=setting, value=value, menu='focal', caption=caption, instructions=self.board.instructions))

    # Mode dial

    def control_position(self, control_id):
        """The position this run last drove, else the declared power-on position."""
        if control_id != 'mode_dial':
            raise ValueError(f'{self.BODY} tracks no position of {control_id}')
        return getattr(self, '_mode_dial', None) or self._observation['still_setup']['mode_dial_at_boot']

    def _turn_mode_dial(self, position):
        # The guide can open after the previous turn settled; it holds the dial until it is closed.
        if self._mic_remote_guide_shown():
            self._skip_mic_remote_guide()
        row = self._position_row('mode_dial', position)
        channel, sample = self._pressed_sample(row['scanner']['witness'])
        self.board.set_adc_input(channel, sample)
        self._wait_scanner(row, self._ids().pressed, f'mode dial {position}')
        self._mode_dial = position
        self._settle(self._execution['page_quiet_instructions'])
        if self._mic_remote_guide_shown():
            self._skip_mic_remote_guide()

    def _mic_remote_guide_shown(self):
        """Whether the screen shows the stock CHECK MIC/REMOTE RELEASE SETTING guide: a white box across the
        centre of the screen (`MIC_REMOTE_GUIDE_BOX`, in 720x480 screen pixels), where the REC screen shows grey
        live view and the AF frame. The catalog body declares an external microphone plugged in, and entering the
        movie position shows this guide (OK SET, BACK SKIP)."""
        frame = self._frame
        if frame is None:
            return False
        width, height, rgba = frame['width'], frame['height'], bytes(frame['rgba'])
        left, top, right, bottom = MIC_REMOTE_GUIDE_BOX
        sx, sy = width / 720, height / 480
        samples = white = 0
        for y in range(top, bottom, 6):
            for x in range(left, right, 6):
                offset = 4 * (int(y * sy) * width + int(x * sx))
                samples += 1
                white += min(rgba[offset:offset + 3]) >= 0xf0
        return white * 2 > samples

    def _skip_mic_remote_guide(self):
        """BACK is the guide's own SKIP key: press it and wait until the guide is gone."""
        if self.guide is not None and not self._closed:
            self.guide.report.setdefault('mic_remote_guide', []).append(
                dict(action='BACK (SKIP)', instructions=self.board.instructions))
        self.press('back', until=False)
        self.wait_until(lambda: not self._mic_remote_guide_shown(), 'the MIC/REMOTE guide to close', seconds=3)
        self._settle(self._execution['page_quiet_instructions'])

    def set_mode_dial(self, position):
        """Turn the mode dial to a catalog position: hold its ADC channel at the midpoint of that
        position's runtime interval until the scanner's stable byte shows the position."""
        if self.guide is not None and not self._closed:
            self.guide.input(f'mode_dial.{position}', True, self._seconds())
        self._turn_mode_dial(position)

    def set_input(self, control_id, state, *, edge=None, position=None, steps=None, seconds=3):
        """Buttons and pad directions as on the X-E4; the mode dial's positions through its ADC channel."""
        if state != 'position':
            return super().set_input(control_id, state, edge=edge, position=position, steps=steps,
                                     seconds=seconds)
        if control_id != 'mode_dial' or steps is not None:
            raise ValueError(f'{self.BODY} control-input drives the mode dial position only')
        self._note_input(control_id, edge)
        self._turn_mode_dial(position)
        return self.board.virtual_ticks

    # Card slots

    def _card_slots(self):
        """The body catalog's storage slots: the X-S10 declares one SD slot."""
        from tools import catalog_records
        slots = catalog_records.body(self.catalog.data['body_id'])['storage_slots']
        if len(slots) != 1:
            raise NotImplementedError(f'{self.BODY} adapter models one card slot, the catalog declares {len(slots)}')
        return slots

    def select_card_slot(self, index):
        """A one-slot body records to its only card; there is no stock SELECT SLOT row to set."""
        slots = self._card_slots()
        if index != 0:
            raise ValueError(f'{self.BODY} has no card slot {index + 1}')
        return dict(slot=0, slot_id=slots[0].get('id'), changed=False)

    def observe_card_slot_photo(self, index, photo):
        """The photo is a complete file on the card in the board's only SD slot (slot 0)."""
        from hashlib import sha256
        from tools.emulator.prepare.card import CardFiles
        self._card_slots()
        if index != 0:
            raise ValueError(f'{self.BODY} has no card slot {index + 1}')
        listed = self._photo_inventory().poll(strict=True)
        path = next((name for name in listed if name.upper() == photo['path'].upper()), None)
        if path is None:
            raise RuntimeError(f'{photo["path"]} is not on the card in slot 1')
        payload = CardFiles.for_board(self.board).read(path)
        if len(payload) != photo['bytes']:
            raise RuntimeError(f'{path} on the card is {len(payload)} bytes, the capture saved {photo["bytes"]}')
        saved = dict(kind='sd', slot=0, path=path, bytes=len(payload), sha256=sha256(payload).hexdigest())
        if self.guide is not None:
            self.guide.report.setdefault('card_slots', []).append(dict(
                saved, instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks))
        return saved

    # Movie capture

    # The X-S10 has a movie position on its mode dial (`observation.record_mode.drive_dial`), so it enters movie
    # mode as the X-T3 does; the X-E4 override in between walks a DRIVE menu this body does not declare.
    _enter_movie_record_mode = XT3Camera._enter_movie_record_mode

    def take_movie(self, seconds=1):
        """The shared XP4 movie capture: the mode dial's channel at its declared movie sample (position
        F) until the record-mode byte is movie, a shutter press to start, `seconds` of presentation
        time, a shutter press to stop, one new movie file."""
        self._ensure_shoot_without_lens()
        located = self._observation['record_mode']
        if self.record_mode() != located['movie']:
            self._run(MOVIE_DIAL_SETTLE)
            if self.guide is not None and not self._closed:
                # XT3Camera.take_movie holds the dial's channel at the declared movie sample.
                self.guide.input('mode_dial.F', True, self._seconds())
        movie = XT3Camera.take_movie(self, seconds)
        self._mode_dial = 'F'
        return movie

    # Still capture

    def prepare_still_capture(self):
        """Still path, then the declared shooting mode and SHOOT WITHOUT LENS through native inputs.

        The board models no lens. With SHOOT WITHOUT LENS at its default OFF the shutter does not
        release, and in AUTO the FOCUS MODE row is unavailable, so the mode dial is turned to the
        declared still position first."""
        super().prepare_still_capture()
        declared = self._observation['still_setup']
        if getattr(self, '_mode_dial', None) != declared['mode_dial']:
            self.set_mode_dial(declared['mode_dial'])
        self._ensure_shoot_without_lens()
        if self.guide is not None:
            self.guide.report['fixtures'].append(dict(
                description='X-S10 still setup through native inputs', mode_dial=declared['mode_dial'],
                shoot_without_lens='on', limits=declared['basis']))

    def _ensure_shoot_without_lens(self):
        """SET UP > BUTTON/DIAL SETTING > SHOOT WITHOUT LENS = ON, once per run: the board models
        no lens, and with the default OFF neither the still shutter nor movie recording starts."""
        if not getattr(self, '_shoot_without_lens', False):
            self._menu_choose('shoot_without_lens', 'on')
            self._shoot_without_lens = True

    def prepare_raw_capture(self):
        """The still setup, manual focus, then I.Q. SETTING > IMAGE QUALITY = RAW through the stock menu."""
        self.prepare_still_capture()
        self.start_scene()
        self.set_focus_mode('mf')
        self._menu_choose('image_quality', 'raw')

    def _set_ibis_option(self, option):
        """SHOOTING SETTING > IS MODE through the stock menu. The row is greyed in AUTO, so the mode dial
        goes to the declared still position first; the caller reads the stored value, so the row is not
        reopened."""
        declared = self._observation['still_setup']
        if self.control_position('mode_dial') != declared['mode_dial']:
            self.set_mode_dial(declared['mode_dial'])
        self._menu_choose(self._ibis()['menu_setting'], option, reopen=False)

    def focus_modes(self):
        """The FOCUS MODE options of the stock AF/MF SETTING menu (the X-S10 has no focus selector)."""
        return list(self._menu()['settings']['focus_mode']['options'])

    def set_focus_mode(self, mode):
        """AF/MF SETTING > FOCUS MODE through the stock menu, confirmed by reopening the row. FOCUS MODE
        is greyed out in AUTO, so the mode dial goes to the declared still position first."""
        if mode not in self._menu()['settings']['focus_mode']['options']:
            raise KeyError(f'{self.BODY} FOCUS MODE has no option {mode}')
        declared = self._observation['still_setup']
        if self.control_position('mode_dial') != declared['mode_dial']:
            self.set_mode_dial(declared['mode_dial'])
        self._menu_choose('focus_mode', mode)
