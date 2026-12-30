"""Playback for the X-T30 2.01 stock walkthroughs.

PLAY is the located GPIO contact and DISP/BACK is the located ADC key. `XT30Camera.press`
holds each until the scanner samples it. The shown file is the one the XP4 JPEG decoder
read from slot 0, the body's only SD slot. Which playback page is showing comes from the
declared `playback_pages` stand-in: X-T30 overlay geometry is unmeasured.
"""
from collections.abc import Mapping, Sequence

from emulator.viewer.xt4_212.playback import Playback as _Xt4Playback
from emulator.viewer.xt4_212.playback import box_share_changed


class Playback(_Xt4Playback):
    """The X-T4 playback contract, with the X-T30 page detector declared in the catalog."""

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
            raise ValueError('X-T30 playback pages require a declared box, share, press bound and basis')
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
