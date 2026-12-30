#!/usr/bin/env python3
"""D RANGE PRIORITY row icon: the stock plate template with a framed soft tone curve knocked out."""
import argparse
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
import shapely
from tools.gvff import GVFF
from decomp.mods.lib.resources.plate_icon import plate_icon, WEIGHT, polygon, ring

# Frame in top-left cell units inside plate_icon's SAFE box (4..35 x 3.5..26.5).
FRAME = (8.0, 4.0, 31.0, 26.0)
# The curve's height across the frame: lifted shadows at the left, highlights
# rolled off below the top at the right.
SHADOW, HIGHLIGHT = 0.16, 0.74
STEPS = 32


def priority_motif():
    """A frame whose lower part, under a soft S-curve, is knocked out."""
    x0, y0, x1, y1 = FRAME
    frame = ring(x0, y0, x1 - x0, y1 - y0, WEIGHT)
    ix0, iy0, ix1, iy1 = x0 + WEIGHT, y0 + WEIGHT, x1 - WEIGHT, y1 - WEIGHT
    curve = []
    for step in range(STEPS + 1):
        u = step / STEPS
        level = SHADOW + (HIGHLIGHT - SHADOW) * (0.5 - 0.5 * math.cos(math.pi * u))
        curve.append((ix0 + u * (ix1 - ix0), iy1 - level * (iy1 - iy0)))
    return shapely.union_all([frame, polygon([(ix0, iy1), *curve, (ix1, iy1)])])


def generate(out):
    out.mkdir(parents=True, exist_ok=True)
    name, vector = 'd_range_priority_icon', plate_icon(priority_motif())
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
