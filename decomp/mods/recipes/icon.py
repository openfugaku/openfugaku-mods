#!/usr/bin/env python3
"""NEW RECIPE row icon: the stock plate template with a plus knocked out.

A one-paint plate whose plus is a real hole, so every theme and the selected
row tint the plate like the other mod row icons (menu-theme mod_icon) and the
row background shows through the plus."""
import argparse
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
import shapely
from tools.gvff import GVFF
from decomp.mods.lib.resources.plate_icon import plate_icon, rectangle

# Top-left cell units inside plate_icon's SAFE box (4..35 x 3.5..26.5); the
# same plus the former rectangle drawing knocked out (5 wide, 16/17 long).
CENTER = (19.5, 15.0)
ARM, LENGTH = 5.0, 16.0


def plus_motif():
    cx, cy = CENTER
    return shapely.union_all([rectangle(cx - ARM / 2, cy - LENGTH / 2, ARM, LENGTH),
                              rectangle(cx - LENGTH / 2 - 0.5, cy - ARM / 2, LENGTH + 1.0, ARM)])


def generate(out):
    out.mkdir(parents=True, exist_ok=True)
    name, vector = 'recipes_new_icon', plate_icon(plus_motif())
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
    parser.add_argument('--preview', type=Path, help='also render a PNG here')
    args = parser.parse_args()
    generate(args.out)
    if args.preview:
        from tools.gvff import render
        render(plate_icon(plus_motif()).serialize(), args.preview, scale=8, background=(40, 40, 40, 255))
