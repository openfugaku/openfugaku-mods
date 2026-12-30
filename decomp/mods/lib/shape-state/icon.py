#!/usr/bin/env python3
"""SHAPE & ASPECT page icon: the stock plate template with crop marks knocked out."""
import argparse
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
from tools.gvff import GVFF
from decomp.mods.lib.resources.plate_icon import crop_motif, plate_icon


def generate(out):
    out.mkdir(parents=True, exist_ok=True)
    name, vector = 'shape_page_icon', plate_icon(crop_motif())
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
