#!/usr/bin/env python3
"""FILM EFFECTS row icons in the stock plate template (lib/resources/plate_icon.py):

- film_borders_icon (icons/film_borders.svg): the top left corner of a print
  in its film rebate, sprocket holes along the top edge and hills in the
  picture. The FILM EFFECTS row in the SHOOTING MENU and the FILM BORDERS row
  on its page.
- light_leaks_icon: a film frame with a flare bleeding in from its top right
  corner: a solid core and three tapered rays reaching into the picture.
  The LIGHT LEAKS row on the FILM EFFECTS page.
- negative_icon (icons/negative.svg): the same mountain and sun twice, as a
  light print and as its dark negative. The NEGATIVE row.
- date_stamp_icon: '26 in blocky seven-segment digits, the date back's
  imprint the DATE STAMP draws. The DATE STAMP row.

One palette paint (ICON-DESIGN.md): the themes and the selected and disabled
states color it; "warm" is the leak's shape, not an ink color."""
import argparse
import math
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
import shapely
from tools.gvff import GVFF
from tools.gvff_from_svg import compile_svg
from shapely.geometry import Polygon
from decomp.mods.lib.resources.plate_icon import disc, plate_icon, rectangle, ring

# The leak: a frame, its flare centered on the frame's top right corner.
FRAME = (5.0, 5.0, 29.0, 20.0)       # x, y, width, height
FRAME_WEIGHT = 2.2
CORE = 6.5                           # radius of the solid flare
# Rays bleeding into the picture: angle (degrees, y down: 90 straight down,
# 180 straight left) and the tip's distance from the corner.
RAYS = ((112.0, 17.0), (135.0, 21.0), (158.0, 17.0))
RAY_BASE = 3.6                       # a ray's width where it leaves the core


def leak_corner():
    x, y, width, _ = FRAME
    return x + width - FRAME_WEIGHT / 2, y + FRAME_WEIGHT / 2


def leak_ray(angle, tip):
    """A tapered ray from inside the core to its tip."""
    cx, cy = leak_corner()
    t = math.radians(angle)
    nx, ny = -math.sin(t) * RAY_BASE / 2, math.cos(t) * RAY_BASE / 2
    bx, by = cx + (CORE - 1.0) * math.cos(t), cy + (CORE - 1.0) * math.sin(t)
    return Polygon([(bx + nx, by + ny), (cx + tip * math.cos(t), cy + tip * math.sin(t)), (bx - nx, by - ny)])


def leak_motif():
    """A film frame with a flare bleeding in from its top right corner."""
    x, y, width, height = FRAME
    picture = rectangle(x, y, width, height)
    cx, cy = leak_corner()
    flare = shapely.union_all([disc(cx, cy, CORE), *(leak_ray(*ray) for ray in RAYS)])
    if not picture.contains(flare.difference(disc(cx, cy, CORE))):
        raise ValueError('a flare ray leaves the frame')
    return shapely.union_all([ring(x, y, width, height, FRAME_WEIGHT), flare.intersection(picture)])


# DATE STAMP: seven-segment digits, segments named as on a display.
DIGIT = (9.6, 18.0, 2.4)                   # width, height, segment weight
DIGIT_TOP = 6.0
SEGMENTS = {'2': 'abged', '6': 'afedcg'}


def seven_segment(digit, x):
    width, height, weight = DIGIT
    y, half = DIGIT_TOP, (height - weight) / 2
    segment = {
        'a': rectangle(x, y, width, weight), 'g': rectangle(x, y + half, width, weight),
        'd': rectangle(x, y + 2 * half, width, weight),
        'f': rectangle(x, y, weight, half + weight), 'b': rectangle(x + width - weight, y, weight, half + weight),
        'e': rectangle(x, y + half, weight, half + weight),
        'c': rectangle(x + width - weight, y + half, weight, half + weight)}
    return [segment[name] for name in SEGMENTS[digit]]


def date_stamp_motif():
    """'26: an apostrophe and two seven-segment digits."""
    apostrophe = Polygon([(8.6, DIGIT_TOP), (11.4, DIGIT_TOP), (9.4, DIGIT_TOP + 5.0), (7.2, DIGIT_TOP + 5.0)])
    return shapely.union_all([apostrophe, *seven_segment('2', 13.6), *seven_segment('6', 25.0)])


ICONS = {'light_leaks_icon': leak_motif, 'date_stamp_icon': date_stamp_motif}
SVG_ICONS = {'film_borders_icon': 'film_borders.svg', 'negative_icon': 'negative.svg'}


def vectors():
    yield from ((name, plate_icon(motif())) for name, motif in ICONS.items())
    yield from ((name, compile_svg(HERE / 'icons' / svg)) for name, svg in SVG_ICONS.items())


def generate(out):
    out.mkdir(parents=True, exist_ok=True)
    for name, vector in vectors():
        width, height = (int(value) for value in vector.size)
        blob = vector.serialize()
        assert GVFF.parse(blob).serialize() == blob
        (out / (name + '.c')).write_text(
            '#include "x70_bitmaps.h"\n'
            'static const unsigned char ' + name + '_gvff[] __attribute__((aligned(4))) = {'
            + ','.join(str(value) for value in blob) + '};\n'
            'X70_BITMAP_RESOURCE(' + name + ') = { X70_BITMAP_RESOURCE_MAGIC, '
            f'{width},{height},' + name + '_gvff,sizeof ' + name + '_gvff };\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', required=True, type=Path)
    generate(parser.parse_args().out)
