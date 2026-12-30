"""X-S10 3.11: FILM BORDERS and NEGATIVE in the photograph.

The camera starts with BORDERS saved ON, style 35MM NEGATIVE: one photograph with the frame, one with NEGATIVE ON
instead and one with both OFF. lib/film-border
and lib/film-negative, built for the host, draw the same over the OFF photograph. The edge printing names the camera
(the X-S10 links no film names) as the photograph's own Exif does."""
from io import BytesIO

from PIL import Image

from decomp.mods.lib.film_border.tests import film_border_host
from decomp.mods.lib.film_negative.tests import film_negative_host
from emulator.viewer.xs10_311 import focal_nav as nav
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.still_photos import Photographs, packed, planes, saved, unpacked

EFFECTS = ('FILM EFFECTS',)
BORDERS = (*EFFECTS, 'FILM BORDERS')
NEGATIVE_STYLE = 0          # lib/film-border FM_BORDER_NEGATIVE
ARROW = film_border_host.ARROW
MAKE, MODEL = 271, 272      # Exif tags


def _text(camera, name):
    return bytes(camera.read(camera.mod_address(name), 96)).split(b'\0')[0].decode('latin-1')


@still_capture_inputs
@card_files(saved({'film-borders': {'borders': 'on'}}))
@walkthrough('Frame a photograph with a film border on the X-S10', role='test')
def borders_in_photograph(camera, guide):
    photographs = Photographs(camera, guide, nav)
    photographs.start('borders')
    framed = planes(photographs.take('FILM BORDERS on', 'borders'))
    top, bottom = _text(camera, 'borders_last_top'), _text(camera, 'borders_last_bottom')

    photographs.choose((BORDERS, 'BORDERS', 'OFF'), (EFFECTS, 'NEGATIVE', 'ON'))
    negative = planes(photographs.take('NEGATIVE on', 'borders'))
    photographs.choose((EFFECTS, 'NEGATIVE', 'OFF'))
    off = photographs.take('FILM BORDERS and NEGATIVE off')
    with Image.open(BytesIO(off)) as image:
        exif = image.getexif()
        name = f'{exif[MAKE]} {exif[MODEL]}'
    plain = planes(off)

    with guide.step(f'The frame names the camera: {name}'):
        assert name == 'FUJIFILM X-S10', name
        assert top[:2] == f'{ARROW} ' and top[2:].isdigit(), top        # the photograph's number on the roll
        assert bottom == f'{name} {top}A', (top, bottom)
        expected, _, _, status = film_border_host.draw(film_border_host.build(), packed(plain), NEGATIVE_STYLE, top, bottom)
        assert status == 0, status
        photographs.matches('FILM BORDERS', framed, plain, unpacked(expected), shown=5)
    with guide.step('The photograph is a color negative'):
        expected, _ = film_negative_host.negate(film_negative_host.build(), packed(plain))
        photographs.matches('NEGATIVE', negative, plain, unpacked(expected), shown=20)
