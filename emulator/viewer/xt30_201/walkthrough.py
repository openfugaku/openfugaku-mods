"""X-T30 2.01 walkthrough adapter: a FujiMod SD card image on the strict XP4 board.

Execution, observation and physical input are the XP4 SD card adapter's
(`emulator.viewer.xt3_511.walkthrough`): a strict board with no discovery, LCD frames read
from scanout, ADC ladder buttons and RAM-only state checks. The X-T30 target supplies
stock menu symbols and the native table layout. Still-capture
guides run the modeled still path with a declared X-E4 still-develop stand-in and the
sibling shutter interrupt routes; both are declared stand-ins because X-T30 sensor geometry,
calibration and timing are unmeasured. Every other board profile is refused before a board
is built.
Physical input is the resolved 64-row ADC ladder on channels 1, 5, 6, 7, 9 and 11 (`inputs.adc`),
including the ch9 and ch5 stick-press conjunction, the eight direct scanner pads (`inputs.gpio`,
S1/S2/PLAY/VIEW/DELETE/CARD/POP and the rear-dial press) and the two endless countdown-timer command
dials (`inputs.dials`, rear channels 2/3 and front 4/5). A menu key is released once the firmware's scanner has
registered it (`XT30Camera._hold_input`), because the full declared hold auto-repeats. Playback is the X-T4 contract with the
declared `playback_pages` page detector (`observation.playback_pages`).
"""
from dataclasses import replace

from emulator.viewer.xe4_201.controls import ControlIds
from emulator.viewer.xt30_201.playback import Playback
from emulator.viewer.xt3_511.walkthrough import XT3Camera
from emulator.viewer.xt4_212.shooting import STILL_CAPTURE, Shooting, request_still_path

# Whether a board without the modelled still path has been built in this process: the native module reads
# XT5_STILL_PATH once, so a still-capture run after one would silently run on the other path.
_PLAIN_BOARD_BUILT = False


class XT30Camera(Playback, Shooting, XT3Camera):
    """Strict XP4 graph-board walkthrough camera for the X-T30 2.01."""

    BODY = 'X-T30'
    CARD_FILES = {}  # no menu tree: the menu opens in the STOCK look
    LIMITS = ('Strict XP4 graph-board execution of {start}; screenshots are the LCD '
              'frames the display controller scanned out of what the firmware programmed. Screen '
              'completion is a quiet interval without a new scanned-out frame, not a decoded stock '
              'render-completion proof. The still sensor scene is the host picture named by XT5_SCENE '
              'or the native colour bars, and the still engines develop it through a declared X-E4 '
              'still-develop stand-in; X-T30 sensor geometry, calibration and timing are unmeasured. '
              'Emulator execution is not a physical-camera observation.')
    STARTS = {'image': 'the X-T30 SD card image',
              'stock': 'the X-T30 2.01 update'}
    BOARD_PROFILES = (STILL_CAPTURE,)
    _scanner_ids = None

    def _hold_input(self, name, hold):
        """Hold a menu key until the scanner's stable byte shows it, at most `hold`; other inputs take `hold`.

        The declared hold is about 400 ms on the SD card image's clock, where stock repeats a held direction: one
        DOWN moved the menu cursor two rows."""
        if self._scanner_ids is None:
            self._scanner_ids = ControlIds(self.catalog.firmware_id)
        ids = self._scanner_ids
        rows = [row for row in ids.rows if row.get('debug_key') == name
                and row['scanner']['witness']['input_kind'] == 'kind_1']
        if len(rows) != 1:
            super()._hold_input(name, hold)
            return
        address, step = ids.stable_address(rows[0]), self._execution['step_instructions']
        for _ in range(-(-hold // step)):
            self._run(step)
            if self.read(address, 1)[0] == ids.pressed:
                return

    def __init__(self, inventory, output, *, catalog, card_files=None, board_profile=None,
                 settings_capture=None, coherent=None):
        global _PLAIN_BOARD_BUILT
        self.check_options(board_profile, settings_capture)
        self._still_capture = request_still_path(board_profile)
        if self._still_capture and _PLAIN_BOARD_BUILT:
            raise ValueError('The modelled still path is selected once per process: run still-capture guides '
                             'in their own stock run')
        _PLAIN_BOARD_BUILT = _PLAIN_BOARD_BUILT or not self._still_capture
        if self._still_capture:
            from emulator.boards.profile import freeze, thaw
            profile = catalog.profile
            board = thaw(profile.board)
            board['xp4_still_develop'] = thaw(catalog.data['inputs']['still_develop'])
            board['gpio_interrupts'] = thaw(catalog.data['inputs']['gpio_interrupts'])
            gpio = catalog.data['inputs'].get('gpio') or {}
            if gpio.get('levels') is not None:
                declared = board['gpio_input']
                declared['levels'] = [int(word) for word in gpio['levels']]
                if gpio.get('basis'):
                    declared['basis'] = gpio['basis']
            catalog.__dict__['profile'] = replace(profile, board=freeze(board))
        super().__init__(inventory, output, catalog=catalog, card_files=card_files,
                         board_profile=board_profile, settings_capture=settings_capture, coherent=coherent)
        if self._still_capture:
            self.fixtures.append(dict(description='Declared X-E4 still-develop stand-in for X-T30',
                                      limits=catalog.data['inputs']['still_develop']['basis']))
            gpio = catalog.data['inputs'].get('gpio') or {}
            if gpio.get('basis'):
                self.fixtures.append(dict(description='Declared X-T30 GPIO idle words',
                                          limits=gpio['basis']))
