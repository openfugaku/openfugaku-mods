#!/usr/bin/env python3
"""The 65:24 and 7:6 pictures of the X-E5 aspect lists, as C data (X-Processor 5 targets only)."""
from hashlib import sha256
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]
from decomp.mods.lib.picture_shape.xp5.aspect_artwork import xp5_artwork
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, run_generator

# The picture surfaces of stock's lists, in the order xp5_artwork.pictures() returns them.
SURFACES = (('fn', 'fn_aspect_ratio', 2), ('popup', 'fn_image_size', 6),
            ('tile', 'q_image_size', 6), ('value', 'row_image_size', 6))
SOURCES = ('xp5_artwork.py', 'icons/xp5_65_24.svg', 'icons/xp5_7_6.svg')
BADGES = HERE.parents[2] / 'menu-stock-choices/image-size-xt3'
BADGE_SOURCES = ('size_badges.py', 'icons/size_l.svg', 'icons/size_m.svg', 'icons/size_s.svg')


def numbers(data):
    return '{' + ','.join(str(byte) for byte in data) + '}'


def generate(out, target):
    firmware = StockInputs(target['firmware'])
    inputs = dict(firmware.inputs)
    for path in [HERE / name for name in SOURCES] + [BADGES / name for name in BADGE_SOURCES] + [
            HERE / 'generate.py', ROOT / 'tools/gvff.py', ROOT / 'tools/gvff_from_svg.py']:
        inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    out.mkdir(parents=True, exist_ok=True)
    header = ['/* Generated from the drawn aspect and IMAGE SIZE icons. */',
              '#ifndef SHAPE_ASPECT_RATIO_XP5_ARTWORK_GENERATED_H',
              '#define SHAPE_ASPECT_RATIO_XP5_ARTWORK_GENERATED_H']
    source = ['#include "shape_aspect_ratio_xp5_artwork.generated.h"']
    if target['firmware'].startswith('xe5-'):
        blobs = {name: (width, height, blob) for name, width, height, blob in xp5_artwork.pictures()}
        for name, (width, height, blob) in blobs.items():
            source.append(f'static const unsigned char {name}[] __attribute__((aligned(8))) = {numbers(blob)};')
        for short, layout, count in SURFACES:
            names = [name for name in blobs if name.startswith(layout + '_')]
            if len(names) != count:
                raise ValueError(f'{layout}: {len(names)} pictures, expected {count}')
            width, height, _ = blobs[names[0]]
            header.append(f'#define SHAPE_XP5_ARTWORK_{short.upper()}_COUNT {count}u')
            header.append(f'#define SHAPE_XP5_ARTWORK_{short.upper()}_WIDTH {width}u')
            header.append(f'#define SHAPE_XP5_ARTWORK_{short.upper()}_HEIGHT {height}u')
            header.append(f'extern const unsigned char *const shape_xp5_artwork_{short}[];')
            source.append(f'const unsigned char *const shape_xp5_artwork_{short}[] = {{'
                          + ', '.join(names) + '};')
    header.append('#endif')
    (out / 'shape_aspect_ratio_xp5_artwork.generated.h').write_text('\n'.join(header) + '\n')
    (out / 'shape_aspect_ratio_xp5_artwork.generated.c').write_text('\n'.join(source) + '\n')
    return inputs


if __name__ == '__main__':
    run_generator(generate, target_context=True)
