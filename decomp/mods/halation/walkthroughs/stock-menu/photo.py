"""X-S10 3.11: HALATION in the photograph.

The sensor sees small bright lights in front of a dark ground. The camera starts with HALATION STRONG, color RED and
size LARGE saved: one photograph with them, one with WARM and one with HALATION OFF. lib/halation, built for the host
and run with the cell size and the spread the camera used, draws both glows over the OFF photograph."""
import dataclasses
from io import BytesIO

import numpy as np
from PIL import Image, ImageDraw

from decomp.mods.lib.halation.tests import halation_host
from emulator.viewer.xs10_311 import focal_nav as nav
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.still_photos import Photographs, distance, packed, planes, saved, unpacked

WIDTH, HEIGHT = 6240, 4160
STRONG, LARGE = 3, 2                    # x70_halation.h X70_HALO_*
COLORS = {'RED': 2, 'WARM': 0}
HALATION = ('FILM EFFECTS', 'HALATION')


def _scene():
    """A BMP: round lights of 40 to 240 pixels on a dark ground, and a grey wall at the right."""
    picture = Image.new('RGB', (WIDTH, HEIGHT), (22, 24, 28))
    draw = ImageDraw.Draw(picture)
    draw.rectangle((WIDTH * 3 // 4, 0, WIDTH, HEIGHT), fill=(120, 120, 120))
    for row in range(6):
        for column in range(9):
            x, y, radius = 350 + 690 * column, 350 + 690 * row, 20 + 20 * ((row + column) % 6)
            draw.ellipse((x - radius, y - radius, x + radius, y + radius), fill=(255, 255, 255))
    out = BytesIO()
    picture.save(out, 'BMP')
    return out.getvalue()


@still_capture_inputs
@card_files(saved({'halation': {'strength': 'strong', 'color': 'red', 'size': 'large'}}))
@walkthrough('Photograph lights with HALATION on the X-S10', role='test')
def halation_in_photograph(camera, guide):
    camera.board.native.set_scene_picture(bmp=_scene())
    camera.board.native.set_scene_ev(1.0)       # at 0 the photograph's white is 238, under the effect's threshold of 244
    guide.report['fixtures'].append(dict(
        description='Bright lights on a dark ground as the sensor picture', limits='A drawn picture.'))
    photographs = Photographs(camera, guide, nav)
    photographs.start('halation')
    on, used = {}, {}
    for color in COLORS:
        if on:
            photographs.choose((HALATION, 'COLOR', color))
        on[color] = planes(photographs.take(f'HALATION STRONG, {color}, LARGE', 'halation'))
        state = {name: nav.mod_int(camera, f'halation_{name}') for name in ('last_status', 'last_lit', 'cell', 'scale')}
        print('HALATION PASS', color, state, 'brightest', int(on[color][..., 0].max()),
              'over 244:', int((on[color][..., 0] >= 244).sum()), flush=True)
        assert state['last_status'] == 0 and state['last_lit'] > 0, (state, int(on[color][..., 0].max()))
        used[color] = dict(reduction=nav.mod_int(camera, 'halation_cell'), scale=nav.mod_int(camera, 'halation_scale'))
    photographs.choose((HALATION, 'STRENGTH', 'OFF'))
    off = planes(photographs.take('HALATION off'))

    engine = halation_host.Engine(halation_host.build(half=0))
    drawn = {color: unpacked(engine.run(packed(off), dataclasses.replace(
        engine.setting(STRONG, index, LARGE, WIDTH), **used[color]))[0]) for color, index in COLORS.items()}
    for color, other in (('RED', 'WARM'), ('WARM', 'RED')):
        with guide.step(f'The lights glow {color}'):
            print('HALATION PHOTOGRAPH', color, used[color], 'over the other color',
                  round(distance(on[color], drawn[other]), 3), 'dark ground', on[color][60, 60].tolist(), flush=True)
            photographs.matches(f'HALATION {color}', on[color], off, drawn[color], shown=0.3)
            assert distance(on[color], drawn[color]) < 0.5 * distance(on[color], drawn[other]), color
