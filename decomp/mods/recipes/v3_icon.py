#!/usr/bin/env python3
"""Fixed-color v3 row values: the yellow protected key and the red change dot.

The shapes are SVG illustrations in icons/, compiled to GVFF like the menu
artwork; this script replaces the palette ink with the fixed color each
marker needs and wraps the vectors in bitmap resources."""
import argparse
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
from tools.gvff import GVFF, Paint
from tools.gvff_from_svg import compile_svg


ICONS = Path(__file__).resolve().parent / 'icons'
YELLOW = (1.0, 0.85, 0.0)
RED = (1.0, 0.0, 0.0)


def word(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def paint(color):
    # Alpha 2 is the stock fixed-RGB marker; OpenVG clamps it to opaque.
    return Paint([0, 0x1b00, word(color[0]), word(color[1]), word(color[2]),
                  word(2.0), 0, 0, 0])


def icon(name, color):
    vector = compile_svg(ICONS / name)
    vector.paints[0] = paint(color)
    return vector


def key_vector():
    return icon('protected_key.svg', YELLOW)


def dot_vector():
    return icon('change_dot.svg', RED)


def emit(pathname, name, vector):
    width, height = (int(value) for value in vector.size)
    blob = vector.serialize()
    assert GVFF.parse(blob).serialize() == blob
    pathname.write_text(
        '#include "x70_bitmaps.h"\n'
        'static const unsigned char ' + name + '_gvff[] __attribute__((aligned(4))) = {'
        + ','.join(str(value) for value in blob) + '};\n'
        'X70_BITMAP_RESOURCE(' + name + ') = { X70_BITMAP_RESOURCE_MAGIC, '
        f'{width},{height},' + name + '_gvff,sizeof ' + name + '_gvff };\n')


def generate(out):
    out.mkdir(parents=True, exist_ok=True)
    emit(out / 'recipes_key_icon.c', 'recipes_key_icon', key_vector())
    emit(out / 'recipes_dot_icon.c', 'recipes_dot_icon', dot_vector())


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--preview', type=Path, help='also render PNGs here')
    args = parser.parse_args()
    generate(args.out)
    if args.preview:
        from tools.gvff import render
        args.preview.mkdir(parents=True, exist_ok=True)
        for name, vector, scale in (('protected_key', key_vector(), 8),
                                    ('change_dot', dot_vector(), 16)):
            render(vector.serialize(), args.preview / (name + '.png'), scale=scale,
                   background=(40, 40, 40, 255))
