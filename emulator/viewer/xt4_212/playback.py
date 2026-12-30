"""Playback for the X-T4 2.12 stock walkthroughs: PLAY, the file the JPEG decoder consumed and the DISP/BACK pages.

Observation only. The displayed file is identified by the JPEG decoder device: its input pointer (register word 0x10c)
and byte count (0x110) must hold bytes identical to a file on the card, the register layout the EXR II decoder model
also uses (`emulator.viewer.playback_transfers`). The information pages are told apart by what the display scanned
out: the number of layers composed and the part of the picture a page's overlay covers. Shown dimensions are those
of the decoded card file, as the stream the decoder read is that file.
"""
import json

from tools.emulator.prepare.card import CardFiles

DECODER = 'xp4-jpeg-decoder'
SOURCE_WORD, BYTES_WORD = '268', '272'
# How long one picture may take to reach the decoder while others can be stepped to. Without a key stock blanks Playback
# (UI mode 14) 1.45 guest seconds after it is drawn, and 1.6 after a RIGHT; RIGHT no longer steps then. A picture reaches
# the decoder within 0.1. Measured on the X-T4 2.12 after RAW CONVERSION.
STEP_SECONDS = 1
# DISP/BACK pages in playback, in press order from the page PLAY opens: the basic overlay, the picture alone,
# then the histogram page (layers: overlay and picture, picture only, overlay and picture).
PAGE_PRESSES = 4
# The histogram page's overlay box in the 900 x 600 rear frame: left, top, right, bottom.
HISTOGRAM_BOX = (460, 50, 820, 470)
# Share of the box's pixels that differ from the picture-only frame on the histogram page (about 0.9) and the basic page (0).
HISTOGRAM_SHARE = 0.5


def box_share_changed(rgba, reference, width, box):
    """Fraction of the pixels in `box` that differ between two RGBA frames of `width` pixels."""
    left, top, right, bottom = box
    changed = total = 0
    for y in range(top, bottom, 2):
        start = (y * width + left) * 4
        stop = (y * width + right) * 4
        row, ref = rgba[start:stop], reference[start:stop]
        for x in range(0, len(row), 8):
            total += 1
            changed += row[x:x + 3] != ref[x:x + 3]
    return changed / total


class Playback:
    """Mixin of `XT4Camera`: the playback guide contract."""

    def _decoded_card_file(self, photo):
        """Whether the JPEG decoder's latest input is exactly the card file `photo` names."""
        devices = self.board.state()['bus']['devices']
        state = next(device['state'] for device in devices if device.get('kind') == DECODER)
        source, length = state['words'].get(SOURCE_WORD), state['words'].get(BYTES_WORD)
        data = self._card_bytes(photo)
        return length == len(data) and source is not None and self.read(source, length) == data

    def _card_bytes(self, photo):
        cache = self.__dict__.setdefault('_card_bytes_cache', {})
        key = (self._card_reader_key(), photo['path'])
        if key not in cache:
            cache[key] = CardFiles.for_board(self._card_reader()).read(photo['path'].removeprefix('C:'))
        return cache[key]

    def _card_reader_key(self):
        """Which SD card `_card_reader` reads: one slot here."""
        return 0

    def _card_reader(self):
        """The board as the reader of the SD card stills record to (one SD slot here)."""
        return self.board

    def _layers(self):
        return None if self._frame is None else self._frame['state']['layers']

    def _press_back(self):
        self.press('back', until=False)
        self._settle(self._execution['page_quiet_instructions'])

    def _wait_decoded(self, photo, seconds):
        spaced = [self.board.instructions]

        def decoded():
            if self.board.instructions - spaced[0] < 50_000_000:
                return False
            spaced[0] = self.board.instructions
            return self._decoded_card_file(photo)
        self.wait_until(decoded, 'the JPEG decoder to read the captured file', seconds=seconds)

    def press_play(self):
        """PLAY from REC to a drawn Playback screen.

        The camera drops a PLAY press that comes while it is still storing the last capture, so PLAY is pressed
        again when REC holds, as `return_to_shooting` does."""
        play = self.catalog.modes['play']
        for _ in range(4):
            self.press('playback', until=False)
            try:
                self.wait_until(lambda: self.mode() == play, 'PLAY mode', seconds=3)
                break
            except TimeoutError:
                continue
        self.wait_until(lambda: self.mode() == play and self._drawn(), 'the Playback screen', seconds=10)

    def enter_playback(self, photo):
        """PLAY from REC: UI mode PLAY, a drawn frame and the decoder reading this card file.

        PLAY opens on the picture last viewed, which is not always the newest one (after RAW CONVERSION it is the RAW
        file converted). RIGHT steps to the next picture until the decoder reads `photo`, at most once per picture on
        the card, before stock blanks the screen (`STEP_SECONDS`)."""
        if self.mode() != self.catalog.modes['record']:
            raise ValueError('Playback is entered from REC')
        self.press_play()
        others = len(self._photo_inventory().poll(strict=True)) - 1
        try:
            self._wait_decoded(photo, seconds=STEP_SECONDS if others > 0 else 10)
        except TimeoutError:
            for step in range(others):
                self.press('right', until=False)
                try:
                    self._wait_decoded(photo, seconds=STEP_SECONDS)
                    break
                except TimeoutError:
                    pass
            else:
                raise
        self._settle(self._execution['page_quiet_instructions'])
        self._page = 'basic'
        return dict(path=photo['path'], dimensions=tuple(photo['dimensions']), mode=self.mode(),
                    decoded_bytes=photo['bytes'])

    def _picture_alone(self):
        """Press DISP/BACK until the display composes the picture only; keep that frame as the reference."""
        for _ in range(PAGE_PRESSES):
            if self._layers() == 1:
                break
            self._press_back()
        if self._layers() != 1:
            raise AssertionError('DISP/BACK never showed the picture without its overlay')
        self._reference = bytes(self._frame['rgba'])

    def show_photo_information_off(self):
        """The page without information: the display composes the decoded picture alone."""
        self._picture_alone()
        return dict(osd_group=False, photo_visible=self._drawn(), layers=self._layers())

    def show_photo_information(self):
        """The histogram page: an overlay covers the box where the picture alone shows only the picture."""
        photo = self._last_photo
        self._picture_alone()
        for _ in range(PAGE_PRESSES):
            self._press_back()
            share = box_share_changed(bytes(self._frame['rgba']), self._reference, self._frame['width'],
                                      HISTOGRAM_BOX)
            if self._layers() == 2 and share >= HISTOGRAM_SHARE:
                return dict(info_display=True, dimensions=tuple(photo['dimensions']), layers=2,
                            histogram_share=round(share, 2))
        raise AssertionError('DISP/BACK never showed the histogram page')

    # Movie playback: PLAY opens the newest file's standby screen, the focus stick DOWN plays and pauses it, and UP
    # stops it (the X-E4 sequence, on this body's bound keys). Proof is the video unit's own counters: `decoded`
    # counts the pictures the Mali-V61 model returned in a decode session and `slices` the bitstream buffers that held
    # an H.264 slice, together with new LCD frames published while it plays.

    def _mali(self):
        """The declared XP4 video unit's state (`xp4-mali-v61` device kind)."""
        states = json.loads(self.board.native.device_states('xp4-mali-v61'))
        if len(states) != 1:
            raise RuntimeError(f'Expected one XP4 video unit, found {len(states)}')
        return states[0]

    def _frame_sequence(self):
        return None if getattr(self, '_frame', None) is None else self._frame['sequence']

    def enter_movie_playback(self, movie):
        """PLAY to the newest file, then DOWN to play it: pictures decoded by the video unit from slice-bearing
        bitstreams, and new LCD frames published while it plays."""
        if movie['path'].upper() not in {path.upper() for path in self._movies()}:
            raise ValueError('Requested movie is not on the SD card')
        play = self.catalog.modes['play']
        if self.mode() != play:
            self.press('playback', until=False)
            self.wait_until(lambda: self.mode() == play, 'the Playback screen', seconds=10)
        self._settle(self._execution['page_quiet_instructions'])
        before = self._mali()
        decoded_at, slices_at, sequence_at = before.get('decoded', 0), before.get('slices', 0), self._frame_sequence()
        self.press('down', until=False)
        decoded, displayed, sequence = 0, 0, sequence_at

        def playing():
            nonlocal decoded, displayed, sequence
            now = self._mali()
            decoded = now.get('decoded', 0) - decoded_at
            shown = self._frame_sequence()
            if shown != sequence:
                sequence = shown
                if shown is not None and self.mode() == play:
                    displayed += 1
            return decoded > 0 and now.get('slices', 0) > slices_at and displayed > 0

        try:
            self.wait_until(playing, 'the stock movie playing', instruction_limit=20_000_000_000)
        except (TimeoutError, RuntimeError) as error:
            state = self._mali()
            raise RuntimeError(
                f'X-T4 movie playback did not play: mode={self.mode()} play={play} '
                f'decoded={state.get("decoded")} slices={state.get("slices")} '
                f'no_slice={state.get("no_slice")} mode(unit)={state.get("mode")} '
                f'owed={state.get("owed")} probes={state.get("probes")} ({error})') from error
        result = dict(path=movie['path'], decoded_frames=decoded, displayed_frames=displayed,
                      slices=self._mali().get('slices', 0) - slices_at, mode=self.mode(),
                      instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks)
        if getattr(self, 'guide', None) is not None:
            self.guide.report.setdefault('movie_playback', []).append(dict(result, step='play'))
        return result

    def pause_movie_playback(self):
        """DOWN while the movie plays: the video unit decodes no new picture and no new LCD frame is published
        over the hold."""
        hold = 300_000_000
        self.press('down', until=False)
        self._settle(self._execution['quiet_instructions'])
        start = self._mali().get('decoded', 0)
        sequence = self._frame_sequence()
        self._run(hold)
        if self._mali().get('decoded', 0) != start or self._frame_sequence() != sequence:
            raise RuntimeError('The X-T4 movie did not stay paused after DOWN')
        result = dict(paused=True, decoded_frames=start, instructions=self.board.instructions,
                      virtual_ticks=self.board.virtual_ticks)
        if getattr(self, 'guide', None) is not None:
            self.guide.report.setdefault('movie_playback', []).append(dict(result, step='pause'))
        return result

    def stop_movie_playback(self):
        """UP while the movie plays or is paused: no new picture is decoded over a following hold and playback mode
        is kept (the standby screen)."""
        self.press('up', until=False)
        self._settle(self._execution['quiet_instructions'])
        start = self._mali().get('decoded', 0)
        self._run(300_000_000)
        if self._mali().get('decoded', 0) != start or self.mode() != self.catalog.modes['play']:
            raise RuntimeError('The X-T4 movie did not stop after UP')
        result = dict(stopped=True, decoded_frames=start, mode=self.mode(),
                      instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks)
        if getattr(self, 'guide', None) is not None:
            self.guide.report.setdefault('movie_playback', []).append(dict(result, step='stop'))
        return result
