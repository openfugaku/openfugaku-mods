"""Playback for the X-E4 2.01 stock walkthroughs.

PLAY is the located GPIO contact and DISP/BACK is the located ADC key. `XE4Camera.press`
holds each until the scanner samples it. The shown file is the one the XP4 JPEG decoder
read from slot 0, the body's only card. Which playback page is showing comes from the
declared `playback_pages` stand-in: X-E4 overlay geometry is unmeasured.
"""
from collections.abc import Mapping, Sequence

from emulator.viewer.xt4_212.playback import Playback as _Xt4Playback
from emulator.viewer.xt4_212.playback import box_share_changed


class Playback(_Xt4Playback):
    """The X-T4 playback contract, with the X-E4 page detector declared in the catalog."""

    def _pages(self):
        spec = self._observation.get('playback_pages')
        box = spec.get('histogram_box') if isinstance(spec, Mapping) else None
        share = spec.get('histogram_share') if isinstance(spec, Mapping) else None
        presses = spec.get('page_presses') if isinstance(spec, Mapping) else None
        # The catalog freezes JSON objects and arrays, so the declaration arrives as a mapping and a tuple.
        if (not isinstance(spec, Mapping) or not isinstance(spec.get('basis'), str) or not spec['basis'].strip()
                or isinstance(box, (str, bytes)) or not isinstance(box, Sequence) or len(box) != 4
                or any(type(value) is not int for value in box)
                or type(share) not in (int, float) or not 0 < float(share) <= 1
                or type(presses) is not int or presses < 1):
            raise ValueError('X-E4 playback pages require a declared box, share, press bound and basis')
        return spec

    def _picture_alone(self):
        """Press DISP/BACK until the display composes the picture only; keep that frame as the reference."""
        for _ in range(self._pages()['page_presses']):
            if self._layers() == 1:
                break
            self._press_back()
        if self._layers() != 1:
            raise AssertionError('DISP/BACK never showed the picture without its overlay')
        self._reference = bytes(self._frame['rgba'])

    # Movie playback: PLAY opens the newest file's standby screen, the focus stick
    # DOWN plays and pauses it, and UP stops it (the X-T5 adapter's sequence, on this
    # body's located keys). Proof is the video unit's own counters: `decoded` counts
    # the pictures the Mali-V61 model returned in a decode session and `slices`
    # counts the bitstream buffers it read that held an H.264 slice, together with
    # new LCD frames published while it plays. The state words of the stock movie
    # playback machine are not located on this body, so no state word is read; the
    # counters are the firmware-visible behaviour of the decode sessions it starts.

    def _mali(self):
        """The declared XP4 video unit's state (`xp4-mali-v61` device kind)."""
        import json
        states = json.loads(self.board.native.device_states('xp4-mali-v61'))
        if len(states) != 1:
            raise RuntimeError(f'Expected one XP4 video unit, found {len(states)}')
        return states[0]

    def _frame_sequence(self):
        return None if getattr(self, '_frame', None) is None else self._frame['sequence']

    def enter_movie_playback(self, movie):
        """PLAY to the newest file, then 8DIR_D to play it: pictures decoded by the video
        unit from slice-bearing bitstreams, and new LCD frames published while it plays."""
        if movie['path'].upper() not in {path.upper() for path in self._movies()}:
            raise ValueError('Requested movie is not on the SD card')
        play = self.catalog.modes['play']
        if self.mode() != play:
            self.press('playback', until=False)
            self.wait_until(lambda: self.mode() == play, 'the Playback screen', seconds=10)
        self._settle(self._execution['page_quiet_instructions'])
        before = self._mali()
        decoded_at, slices_at, sequence_at = before.get('decoded', 0), before.get('slices', 0), self._frame_sequence()
        self._press_debug_key('8DIR_D')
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
                f'X-E4 movie playback did not play: mode={self.mode()} play={play} '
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
        """8DIR_D while the movie plays: the video unit decodes no new picture and no new
        LCD frame is published over the hold (`hold_seconds` of presentation time)."""
        hold = 300_000_000
        self._press_debug_key('8DIR_D')
        self._settle(self._execution['quiet_instructions'])
        start = self._mali().get('decoded', 0)
        sequence = self._frame_sequence()
        self._run(hold)
        if self._mali().get('decoded', 0) != start or self._frame_sequence() != sequence:
            raise RuntimeError('The X-E4 movie did not stay paused after 8DIR_D')
        result = dict(paused=True, decoded_frames=start, instructions=self.board.instructions,
                      virtual_ticks=self.board.virtual_ticks)
        if getattr(self, 'guide', None) is not None:
            self.guide.report.setdefault('movie_playback', []).append(dict(result, step='pause'))
        return result

    def stop_movie_playback(self):
        """8DIR_U while the movie plays or is paused: the video unit decodes no new picture
        over a following hold and playback mode is kept (the standby screen)."""
        self._press_debug_key('8DIR_U')
        self._settle(self._execution['quiet_instructions'])
        start = self._mali().get('decoded', 0)
        self._run(300_000_000)
        if self._mali().get('decoded', 0) != start or self.mode() != self.catalog.modes['play']:
            raise RuntimeError('The X-E4 movie did not stop after 8DIR_U')
        result = dict(stopped=True, decoded_frames=start, mode=self.mode(),
                      instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks)
        if getattr(self, 'guide', None) is not None:
            self.guide.report.setdefault('movie_playback', []).append(dict(result, step='stop'))
        return result

    def show_photo_information(self):
        """The histogram page: an overlay covers the declared box where the picture alone shows only the picture."""
        photo = self._last_photo
        spec = self._pages()
        box = tuple(spec['histogram_box'])
        share_min = float(spec['histogram_share'])
        self._picture_alone()
        for _ in range(spec['page_presses']):
            self._press_back()
            share = box_share_changed(bytes(self._frame['rgba']), self._reference,
                                      self._frame['width'], box)
            if self._layers() == 2 and share >= share_min:
                return dict(info_display=True, dimensions=tuple(photo['dimensions']), layers=2,
                            histogram_share=round(share, 2))
        raise AssertionError('DISP/BACK never showed the histogram page')
