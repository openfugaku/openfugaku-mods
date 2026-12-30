"""X-E3 stock still-picture and playback guides on the application graph."""

from contextlib import ExitStack
from hashlib import sha256
import json
from pathlib import Path

from emulator.viewer.camera import Camera

from .controls import driver as stock_control_driver
from .startup import HEADER_SHA256, STARTUP_IMAGES, UI_MODE, read_startup
from .stock import (REC_CAPTURE, capture_photo, open_stock_board, play_photo, press, run,
                    wait_for_lcd, wait_for_live_view_after_photo)


PLAY_PAGE = {1: 0x0230e510, 2: 0x02314590}
CLEAN_PAGES = {0x104, 0x105}
INFO_PAGES = {0x10c, 0x10d}


class Xe3StockCamera(Camera):
    ticks_per_second = 48_000_000

    def __init__(self, inventory, output, *, catalog, card_files, board_profile, settings_capture,
                 stock_start):
        from tools.walkthroughs.fixtures import checked_files

        if board_profile not in (None, {'inputs': 'still-capture'}) or settings_capture is not None:
            raise ValueError('The X-E3 stock SD graph requires the declared still-photo fixture')
        self.catalog = catalog
        self.inventory = inventory
        self.output = Path(output)
        self.guide = None
        self._playback_frames = catalog.data['still_scene']['playback_lcd_sha256']
        selector = stock_start.device_selector
        inputs = read_startup(catalog.entry, selector, stock_start.card, None)
        donor = catalog.profile.donor
        files = checked_files(card_files)
        self._stack = ExitStack()
        with ExitStack() as stack:
            self.boot = stack.enter_context(open_stock_board(
                selector, *inputs, donor=donor, neutral_focus_stick=True, card_files=files))
            self.board = self.boot.board
            self._inputs = stock_control_driver(self.board, inputs[1], self.boot.adc, self.boot.config_pointer)
            self._play_page_address = PLAY_PAGE[selector]
            self.options = dict(device_selector=selector, peripheral_fixture=donor.firmware_id,
                                execution_policy='exact', start='stock SD application handoff')
            self.fixtures = [dict(
                description='Verified X-E3 stock SD files with shared X-T20 peripheral fixtures',
                device_selector=selector, ffsys_sha256=HEADER_SHA256,
                ffboot_sha256=STARTUP_IMAGES[selector][1], start='ROM handoff',
                lens='FLSNW039', still_calibration=self.boot.still_calibration,
                setup=self.boot.setup, rec=self.boot.rec)]
            self._stack = stack.pop_all()

    def close(self):
        self._stack.close()

    def start_recording(self, guide):
        self.guide = guide
        guide.report['fixtures'].extend(self.fixtures)
        guide.report['profile'] = self.options
        guide.report['stock_sd'] = dict(self.fixtures[0])

    def stop_recording(self):
        self.guide = None

    def begin_segment(self):
        self._start_tick = self.board.virtual_ticks

    def _seconds(self):
        return (self.board.virtual_ticks - self._start_tick) / self.ticks_per_second

    def mode(self):
        return self.board.read_memory(UI_MODE, 1)[0]

    def capture(self):
        from fujimod.recording import Frame

        mode = self.mode()
        receipt, (output, sequence, width, height, rgba) = wait_for_lcd(
            self.board, mode, REC_CAPTURE if mode == 3 else None, overlays=True if mode == 3 else None,
            budget=120_000_000, step=4_000_000)
        if self.guide is not None:
            self.guide.report.setdefault('captures', []).append(dict(
                output=output, sequence=sequence, width=width, height=height, frame_tick=receipt['tick'],
                instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks))
        rgb = bytearray(width * height * 3)
        for channel in range(3):
            rgb[channel::3] = rgba[channel::4]
        return Frame.rgb(width, height, bytes(rgb))

    def prepare_still_capture(self):
        if self.mode() != 3:
            raise RuntimeError('The X-E3 still-photo fixture requires live view')

    def start_scene(self):
        """The declared sensor scene is already on the graph."""

    def set_focus_mode(self, mode):
        if mode != 'mf':
            raise ValueError('Only the verified X-E3 manual-focus fixture is available')
        self.board.native.xpp_gpio_input('gpio', 3, 13, True)
        self.board.native.xpp_gpio_input('gpio', 3, 14, False)

    def _record_control(self, name):
        def observe(held):
            if self.guide is not None:
                self.guide.input(name, held, self._seconds())
        return observe

    def take_photo(self):
        receipt, self._photo_payload = capture_photo(self.board, on_shutter=self._record_control('shutter_button'))
        resumed = wait_for_live_view_after_photo(self.board)
        photo = dict(receipt, dimensions=(receipt['width'], receipt['height']))
        self._photo = photo
        if self.guide is not None:
            self.guide.report['stock_sd'].update(photo=photo, rec_after_photo=resumed)
        return photo

    def enter_playback(self, photo):
        if photo != getattr(self, '_photo', None):
            raise ValueError('Playback requires the JPEG captured in this walkthrough')
        self._decoded = play_photo(self.board, self._inputs, self._photo_payload,
                                   on_play=self._record_control('playback_button'))
        shown = dict(path=photo['path'], dimensions=photo['dimensions'], decoder=self._decoded)
        if self.guide is not None:
            self.guide.report['stock_sd']['playback'] = shown
        return shown

    def _page(self):
        return int.from_bytes(self.board.read_memory(self._play_page_address, 2), 'little')

    def _display(self):
        state = json.loads(self.board.native.device_states('xpp-display-output'))[0]
        return dict(state['words'])

    def _photo_plane(self):
        display = self._display()
        extent, address = display.get(0x2c, 0), display.get(0x30, 0)
        width, height = (extent >> 16) + 1, (extent & 0xfff) + 1
        if (not display.get(0, 0) & 1 or display.get(0x10) != 0x333 or address == 0
                or extent & 0xf000f000 or width & 1 or width > 1024 or height > 768):
            raise RuntimeError('The X-E3 LCD has no bounded packed 4:2:2 photo plane')
        pixels = bytes(self.board.read_memory(address, width * height * 2))
        return dict(address=address, width=width, height=height, sha256=sha256(pixels).hexdigest())

    def _playback_page(self, pages, overlays):
        if self.mode() != 4 or not hasattr(self, '_decoded'):
            raise RuntimeError('A playback page requires verified playback of the captured JPEG')
        record = self._record_control('disp_back_button')

        def rendered(lcd_sha256):
            display = self._display()
            control = display.get(0, 0)
            visible = bool(control & 1 and display.get(0x30))
            # PLAYINFO can be in the drawn field while the LCD still shows
            # the preceding full-frame photo.
            expected = self._playback_frames['information' if overlays else 'clean']
            return ((self._page() & 0xfff) in pages and bool(control & 4) == overlays
                    and visible and lcd_sha256 in expected)

        attempts = []
        for _ in range(5):
            # Give PLAY or the previous DISP/BACK release time to settle
            # before presenting the next press to the scanner.
            run(self.board, 24_000_000)
            lcd = json.loads(self.board.native.state())['outputs'].get('0', {})
            sequence = lcd.get('sequence', 0)
            record(True)
            try:
                press(self.board, self._inputs, 'disp_back_button', 24_000_000)
            finally:
                record(False)
            try:
                receipt, frame = wait_for_lcd(
                    self.board, 4, None if overlays else REC_CAPTURE, overlays=overlays,
                    after_sequence=sequence, budget=90_000_000, step=6_000_000, accepts=rendered)
                break
            except TimeoutError:
                attempts.append(f'{self._page():#x}/{self._display().get(0, 0):#x}')
        else:
            raise TimeoutError('DISP/BACK did not reach the requested X-E3 playback page. Observed '
                               + ', '.join(attempts))
        return dict(receipt, path=self._photo['path'], page=self._page(), osd_group=overlays,
                    photo_plane=self._photo_plane()), frame

    def show_photo_information_off(self):
        shown, (_, _, width, height, rgba) = self._playback_page(CLEAN_PAGES, False)
        visible = sum(max(rgba[index:index + 3]) > 8 for index in range(0, len(rgba), 4))
        shown.update(photo_visible=visible * 2 > width * height)
        self._clean_photo_plane = shown['photo_plane']
        if self.guide is not None:
            self.guide.report['stock_sd']['photo_information_off'] = shown
        return shown

    def show_photo_information(self):
        shown, _ = self._playback_page(INFO_PAGES, True)
        plane = shown['photo_plane']
        if any(plane[key] != self._clean_photo_plane[key] for key in ('width', 'height', 'sha256')):
            raise RuntimeError('The photo plane changed between clean playback and the information page')
        shown.update(info_display=True, dimensions=self._photo['dimensions'])
        if self.guide is not None:
            self.guide.report['stock_sd']['photo_information'] = shown
        return shown
