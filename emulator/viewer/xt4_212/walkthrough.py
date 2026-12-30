"""X-T4 2.12 walkthrough adapter: a FujiMod SD card image on the strict XP4 board.

Execution, observation and physical input are the XP4 SD card adapter's
(`emulator.viewer.xt3_511.walkthrough`): a strict board with no discovery, LCD
frames read from scanout and RAM-only state checks. The X-T4 differs in three
ways:

- Start: the camera has the SD autostart installed (internal flash block 0 is the
  builder's patched block, `tools.sd_boot.xp4_sd_autostart`), as after BOOT
  SETUP > AUTOMATIC, and powers on with no button held. The boot ROM boots the
  internal flash, whose patched stage one loads the card's `ffboot.bin`. This is
  how an X-T4 with FujiMod installed starts; with the boot buttons held instead,
  the boot ROM does not program the serial flash pads and the application's
  first mapped flash read refuses.
- Clock: the X-T4 body declares no execution clock, so the board runs at the
  processor's declared rate and instruction counts are not wall time.
- Keys: the menu keys are GPIO contacts the catalog's control IDs name
  (`inputs.gpio` kind `catalog_control_ids`); the X-T4 has no ADC button ladder.
- Movie mode: stock runs without the still-capture profile and SD card image runs
  that select `MOVIE_RECORDING_INPUTS` (or pass `movie=True`) declare the movie
  recording devices (`movie_recording.json`) and `movie_mode.json`.
"""

import json
from pathlib import Path

from emulator.viewer.xt3_511.walkthrough import XT3Camera
from .card_slots import CardSlots, install_card_slots
from .raw_capture import RawCapture
from .controls import Controls
from .lens import Lens
from .playback import Playback
from .shooting import STILL_CAPTURE, Shooting, request_still_path
from .stabilizer import StabilizerLinkIbis
from .stock_menu import StockMenu

MOVIE_RECORDING = Path(__file__).with_name('movie_recording.json')
MOVIE_MODE = Path(__file__).with_name('movie_mode.json')
# The shared board profile a guide selects with tools.walkthroughs.fixtures.movie_recording_inputs.
MOVIE_RECORDING_INPUTS = {'inputs': 'movie-recording'}


# Whether a board without the modelled still path has been built in this process: the native module reads
# XT5_STILL_PATH once, so a still-capture run after one would silently run on the other path.
_PLAIN_BOARD_BUILT = False


class XT4Camera(CardSlots, RawCapture, StabilizerLinkIbis, Shooting, Playback, Controls, Lens, XT3Camera):
    """Strict XP4 graph-board walkthrough camera for the X-T4 2.12."""

    BODY = 'X-T4'
    LIMITS = ('Strict XP4 graph-board execution of {start}; screenshots are the LCD frames the display '
              'controller scanned out of what the firmware programmed. Screen completion is a quiet interval '
              'without a new scanned-out frame, not a decoded stock render-completion proof. The board runs at '
              'the processor\'s declared instruction rate, not the camera\'s. Emulator execution is not a '
              'physical-camera observation.')
    STARTS = {'image': 'the FujiMod SD card image, loaded by the installed SD autostart',
              'stock': 'the X-T4 2.12 update'}
    IMAGE_CLOCK_REQUIRED = False
    BOARD_PROFILES = (STILL_CAPTURE, MOVIE_RECORDING_INPUTS)
    # Virtual ticks per guest second, declared: only a stock walkthrough's guest-time budget reads it.
    ticks_per_second = 1_000_000_000

    def __init__(self, inventory, output, *, catalog, card_files=None, board_profile=None,
                 settings_capture=None, coherent=None, movie=None):
        global _PLAIN_BOARD_BUILT
        self.check_options(board_profile, settings_capture)
        self._still_capture = request_still_path(board_profile)
        if self._still_capture and _PLAIN_BOARD_BUILT:
            raise ValueError('The modelled still path is selected once per process: run still-capture guides '
                             'in their own stock run')
        if movie is None:
            movie = not self._still_capture and (inventory.manifest['mode'] == 'stock'
                                                 or board_profile == MOVIE_RECORDING_INPUTS)
        elif movie and self._still_capture:
            raise ValueError('Movie recording and the still-capture board profile cannot be combined')
        elif not movie and board_profile == MOVIE_RECORDING_INPUTS:
            raise ValueError('The movie-recording board profile requires movie=True')
        _PLAIN_BOARD_BUILT = _PLAIN_BOARD_BUILT or not self._still_capture
        if movie:
            self._install_movie_declaration(catalog)
        if inventory.manifest['mode'] == 'stock':
            install_card_slots(catalog)
        super().__init__(inventory, output, catalog=catalog, card_files=card_files, board_profile=board_profile,
                         settings_capture=settings_capture, coherent=coherent, movie=movie,
                         movie_path=MOVIE_RECORDING)
        if inventory.manifest['mode'] == 'stock' and not self._still_capture:
            scene = catalog.data['inputs'].get('stock_lens_scene')
            if scene is not None and hasattr(self.board.native, 'set_scene_picture'):
                self.board.native.set_scene_picture(scene['picture'])
                self.board.native.set_scene_focus(scene['picture_focus'])
                self.fixtures.append(dict(
                    description='Declared stock-lens scene', picture=scene['picture'],
                    picture_focus=scene['picture_focus'], limits=scene['basis']))
        if self.card is None:
            # AF-C is the board's declared selector idle and the emulator parks its AF-C half press (the LCDC refuses
            # the AF-C panel mode), after which the UI ignores keys; AF-S completes. A stock run starts at S.
            self._move('focus_mode_selector', 'S')
            self.fixtures.append(dict(
                description='Focus selector at S (AF-S)', control='focus_mode_selector',
                limits='Driven through the catalog\'s MF_AF_A contacts after boot and shown by the firmware\'s scanner; '
                       'the board\'s declared idle (C, AF-C) is not modelled for an AF-ON or half press.'))
        if self._still_capture:
            self.fixtures.append(dict(
                description='Modelled still path (XT5_STILL_PATH=real)',
                limits='The sensor read-out, RECC and RESZ develop the declared scene through the colour pages the '
                       'firmware programs; the JPEG encoder and the SD writes are the firmware\'s own.'))

    def _set_ibis_option(self, option):
        """Select an IS MODE popup key through SHOOTING SETTING and return to REC."""
        route = self._ibis()['route']
        menu = StockMenu(self)
        menu.open()
        try:
            menu.reach_path((route['tab'], route['item']), 'IS MODE')
            page = menu.node()
            menu.open_highlighted()
            menu.highlight_choice(option)
            menu.choose(page)
        finally:
            if self.menu_open():
                menu.close()
        self.wait_until(lambda: self.mode() == self.catalog.modes['record'], 'REC after the menu', seconds=3)
        self.return_to_shooting()
        # Give the stabilizer task time to flush the mode command after MENU/OK.
        self._run_for(route['commit_instructions'])

    def starts_from_rom(self, inventory):
        # A stock inventory has no card image: the boot ROM boots the installed update, as on the camera.
        return self.card is None or inventory.start_mode == 'rom'

    def _install_movie_declaration(self, catalog):
        """Add the located record-mode byte and its lever route to this catalog instance (`movie_mode.json`).

        The declaration stays out of walkthrough.json, as the X-E4's does: that file is an input hash of the stock
        records already recorded. The STILL/MOVIE lever is the catalog control the body already declares."""
        from emulator.boards.profile import freeze, thaw
        data = thaw(catalog.data)
        data['observation']['record_mode'] = json.loads(MOVIE_MODE.read_text())
        catalog.__dict__['data'] = freeze(data)

    def _enter_movie_record_mode(self):
        """Move the STILL/MOVIE lever to MOVIE through the catalog control until eRecordMode is the movie value,
        then the focus selector to M.

        In movie mode the X-T4 2.12 half press at S runs the AF the emulator parks (as for AF-C at a still half
        press): the AF brackets show, the picture stops and the full press never reaches the record start (the
        movie state machine at 0x02256424 stays in standby). With the selector at M the same press starts the
        recording (local run, 2026-12-13)."""
        located = self._observation['record_mode']
        lever = located['lever']
        if self.record_mode() != located['movie']:
            self.set_input(lever['control'], 'position', position=lever['position'])
            self.wait_until(lambda: self.record_mode() == located['movie'], 'stock movie record mode', seconds=5)
        self._move('focus_mode_selector', 'M')
        self._settle(self._execution['page_quiet_instructions'])
        self.fixtures.append(dict(
            description='Focus selector at M (MF) for the movie', control='focus_mode_selector',
            limits='The movie half press at S runs AF the emulator does not model (it parks, as for AF-C); the '
                   'recording is made with manual focus.'))
        return dict(lever=dict(control=lever['control'], position=lever['position']), focus='M')

    def state(self):
        return dict(super().state(), menu_node=hex(self.u32(self._observation['menu_node'])))

    def rom_start(self, catalog, card_files):
        """Boot the internal flash: with the SD autostart installed and the card in, no boot button held, or
        (a stock inventory) the installed update alone."""
        from tools.emulator.prepare.xp4_rom_start import rom_start_options
        if self.card is None:
            if card_files:
                raise ValueError('A stock X-T4 start has no preboot card files')
            return (rom_start_options(catalog.firmware_id, None, sd_boot_buttons_held=False),
                    'ROM start of the installed update: every core at the boot ROM reset vector, no boot '
                    'button held; the serial flash holds the registered X-T4 2.12 update. ')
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
        return options, ('ROM start with no boot button held: every core at the boot ROM reset vector, the internal '
                         'flash holding the SD autostart patch in block 0, whose stage one loads the SD card\'s '
                         'ffboot.bin. ')
