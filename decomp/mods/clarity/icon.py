#!/usr/bin/env python3
"""CLARITY row icon: the stock plate template with a disc whose right half is
knocked out and left half kept, a gap between them (local contrast)."""
import argparse
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
import shapely
from tools.gvff import GVFF
from decomp.mods.lib.resources.plate_icon import plate_icon, disc, rectangle

# Top-left cell units inside plate_icon's SAFE box (4..35 x 3.5..26.5).
CENTER = (19.5, 15.0)
RADIUS = 9.0
GAP = 1.2


def contrast_motif():
    """A disc cut by a vertical gap: the left half solid, the right a ring."""
    cx, cy = CENTER
    outer = disc(cx, cy, RADIUS)
    left = outer.intersection(rectangle(cx - RADIUS - 1, cy - RADIUS - 1, RADIUS + 1 - GAP / 2, 2 * RADIUS + 2))
    ring = outer.difference(disc(cx, cy, RADIUS - 2.2)).intersection(
        rectangle(cx + GAP / 2, cy - RADIUS - 1, RADIUS + 1, 2 * RADIUS + 2))
    return shapely.union_all([left, ring])


def generate(out):
    out.mkdir(parents=True, exist_ok=True)
    name, vector = 'clarity_icon', plate_icon(contrast_motif())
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
