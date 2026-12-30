"""X-S10 3.11: MATTE in the photograph.

The sensor sees fine lines, colored checks and gradients, so a displaced color, a wrong size or a seam would show.
The camera starts with WHITE THIN saved: one photograph with it, one with BLACK THICK, one with MATTE OFF and one with
WHITE MEDIUM around FILM BORDERS and DATE STAMP. The mod's own code, built for the host, fits the OFF photograph the
same way, and lib/film-border and the date stamp's model draw theirs over it first. Each photograph is its own matte's picture
and far from OFF and from another size; its border is one neutral color."""
from importlib import import_module
from io import BytesIO

import numpy as np
from PIL import Image

from decomp.mods.lib.film_border.tests import film_border_host
from decomp.mods.matte.tests import matte_host
from emulator.viewer.xs10_311 import focal_nav as nav
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.still_photos import Photographs, distance, packed, planes, saved, unpacked

stamp_pixels = import_module('decomp.mods.date-stamp.walkthroughs.stamp_pixels')
WIDTH, HEIGHT = 6240, 4160
EFFECTS = ('FILM EFFECTS',)
NEGATIVE_STYLE = 0          # lib/film-border FM_BORDER_NEGATIVE
NEUTRAL = 128
LONGEST_STRETCH_MS = 60     # XPP_STILL_SLICE_MS (50) and one step of the kernel's 10 ms clock
LONGEST_CHAIN_MS = 2500     # WHITE THIN, the longest, takes 1.7 s
JPEG_REACH = 16             # pixels from the picture's edge that share a JPEG block with it


def _scene():
    """A BMP: gradients under colored checks, diagonal lines and a line on the middle row, where the pass turns."""
    y, x = np.mgrid[0:HEIGHT, 0:WIDTH]
    picture = np.stack((x * 200 // WIDTH + 30, y * 200 // HEIGHT + 30, 230 - x * 200 // WIDTH), -1).astype(np.uint8)
    checks = (x // 60 + y // 60) % 2 == 0
    left = x < WIDTH // 3
    picture[checks & left] = (200, 40, 40)
    picture[~checks & left] = (40, 60, 200)
    picture[((x + y) % 48 < 5) & (x > WIDTH * 2 // 3)] = (245, 240, 230)
    picture[HEIGHT // 2 - 3:HEIGHT // 2 + 3] = (20, 20, 20)
    out = BytesIO()
    Image.fromarray(picture).save(out, 'BMP')
    return out.getvalue()


def _framed(camera, plane, clock):
    """The packed plane with the frame the camera last printed, then the date inside that frame."""
    top, bottom = (bytes(camera.read(camera.mod_address(name), 96)).split(b'\0')[0].decode('latin-1')
                   for name in ('borders_last_top', 'borders_last_bottom'))
    plane, frame, _, status = film_border_host.draw(film_border_host.build(), plane, NEGATIVE_STYLE, top, bottom)
    assert status == 0, status
    plane = np.ascontiguousarray(plane)
    model = stamp_pixels.model
    status, _ = model.draw(plane.reshape(plane.shape[0], -1), model.text('YMD', **clock), 'ORANGE LED', 'RIGHT',
                           insets=(frame.left, frame.right, frame.bottom))
    assert status == 0, status
    return plane


def _border_is_neutral(photograph, photo, luma):
    """Every pixel of the border, away from the picture's edge, is exactly the matte's gray value without a tint."""
    height, width, _ = photograph.shape
    top, left = photo.top - JPEG_REACH, photo.left - JPEG_REACH
    for side in (photograph[:top], photograph[height - top:], photograph[:, :left], photograph[:, width - left:]):
        assert (side == (luma, NEUTRAL, NEUTRAL)).all(), np.unique(side.reshape(-1, 3), axis=0)[:8]


@still_capture_inputs
@card_files(saved({'matte': {'value': 'white-thin'}}))
@walkthrough('Put a matte around a photograph on the X-S10', role='test')
def matte_in_photograph(camera, guide):
    camera.board.native.set_scene_picture(bmp=_scene())
    guide.report['fixtures'].append(dict(
        description='Fine lines, colored checks and gradients as the sensor picture', limits='A drawn picture.'))
    photographs = Photographs(camera, guide, nav)

    def take(what, *passes):
        jpeg = photographs.take(what, 'matte', *passes)
        assert nav.mod_int(camera, 'FM_PictureShape_fitStatus') == 0
        return jpeg

    photographs.start('matte')
    white = planes(take('MATTE WHITE THIN'))
    shot = guide.report['still_chain'][-1]
    assert shot['stretch_ms'] <= LONGEST_STRETCH_MS and shot['chain_ms'] < LONGEST_CHAIN_MS, shot
    photographs.choose(((), 'MATTE', 'BLACK THICK'))
    black = planes(take('MATTE BLACK THICK'))
    photographs.choose(((), 'MATTE', 'OFF'))
    off = planes(photographs.take('MATTE OFF'))
    photographs.choose(((*EFFECTS, 'FILM BORDERS'), 'BORDERS', 'ON'), ((*EFFECTS, 'DATE STAMP'), 'STAMP', 'ON'),
                       ((), 'MATTE', 'WHITE MEDIUM'))
    jpeg = take('MATTE WHITE MEDIUM around FILM BORDERS and DATE STAMP', 'borders', 'stamp')
    framed, clock = planes(jpeg), stamp_pixels.clock_of(jpeg)

    library, plane = matte_host.build(), packed(off)
    for on, color, size, other in ((white, 'WHITE', 'THIN', 'MEDIUM'), (black, 'BLACK', 'THICK', 'MEDIUM')):
        with guide.step(f'The photograph sits in a {color} {size} matte'):
            expected, photo = matte_host.matted(library, plane, color, size)
            photographs.matches(f'MATTE {color} {size}', on, off, unpacked(expected), shown=5)
            wrong, _ = matte_host.matted(library, plane, color, other)
            assert distance(on, unpacked(wrong)) > 5, ('the photograph shows another size', other)
            _border_is_neutral(on, photo, matte_host.LUMA[color])
    with guide.step('The matte lies around the film border and the date'):
        expected, photo = matte_host.matted(library, _framed(camera, plane, clock), 'WHITE', 'MEDIUM')
        photographs.matches('MATTE WHITE MEDIUM, FILM BORDERS, DATE STAMP', framed, off, unpacked(expected), shown=5)
        inside, _ = matte_host.matted(library, plane, 'WHITE', 'MEDIUM')
        wrong = _framed(camera, inside, clock)
        assert distance(framed, unpacked(wrong)) > 5, 'the frame lies outside the matte'
        _border_is_neutral(framed, photo, matte_host.LUMA['WHITE'])
