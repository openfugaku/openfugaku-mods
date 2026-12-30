#!/usr/bin/env python3
"""AE/AF-LOCK row icon in the stock plate template (lib/resources/plate_icon.py):

- ae_af_lock_icon: a padlock knocked out, its keyhole left in the plate. The
  AE/AF-LOCK row in the SHOOTING MENU (the page's two rows keep their stock
  icons).

One palette paint (lib/menu/ICON-DESIGN.md): the themes and the selected and
disabled states color it."""
import argparse
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
import shapely
from tools.gvff import GVFF
from decomp.mods.lib.resources.plate_icon import disc, plate_icon, polygon, rectangle

# Top-left cell units inside plate_icon's SAFE box (4..35 x 3.5..26.5).
CENTER = 19.5
BODY = (11.0, 13.0, 17.0, 12.5)      # x, y, width, height
SHACKLE_Y = 11.5                     # the shackle arc's centre
SHACKLE = (6.2, 3.8)                 # outer and inner radius
KEYHOLE = (18.2, 2.0)                # the round's centre y and radius


def lock_motif():
    """A padlock: an arched shackle over a body with a keyhole."""
    outer, inner = SHACKLE
    arc = disc(CENTER, SHACKLE_Y, outer).difference(disc(CENTER, SHACKLE_Y, inner))
    arc = arc.intersection(rectangle(CENTER - outer, SHACKLE_Y - outer, 2 * outer, outer))
    legs = [rectangle(CENTER - outer, SHACKLE_Y, outer - inner, BODY[1] - SHACKLE_Y + 0.5),
            rectangle(CENTER + inner, SHACKLE_Y, outer - inner, BODY[1] - SHACKLE_Y + 0.5)]
    y, radius = KEYHOLE
    keyhole = shapely.union_all([disc(CENTER, y, radius),
                                 polygon([(CENTER - 0.9, y), (CENTER + 0.9, y),
                                          (CENTER + 1.5, y + 4.6), (CENTER - 1.5, y + 4.6)])])
    body = rectangle(*BODY).difference(keyhole)
    return shapely.union_all([arc, *legs, body])


ICONS = {'ae_af_lock_icon': lock_motif}


def generate(out):
    out.mkdir(parents=True, exist_ok=True)
    for name, motif in ICONS.items():
        vector = plate_icon(motif())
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
