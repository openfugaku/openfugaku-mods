"""Compile the shared SVGs used by the FujiMod page and its feature rows."""

import argparse
from pathlib import Path

from decomp.tools.modicons import library_svg
from tools.gvff_from_svg import compile_svg, preview

ICONS = {
    'fujimod_icon': 'fujimod.generated',
    'recipe_exif_icon': 'recipe-in-exif',
    'zone_focus_icon': 'zone-focus',
    'hud_layout_icon': 'hud-layout',
    'pixel_map_icon': 'pixel-mapping',
}


def generate(output):
    output.mkdir(parents=True, exist_ok=True)
    for symbol, name in ICONS.items():
        icon = compile_svg(library_svg(name))
        width, height = map(int, icon.size)
        data = ','.join(map(str, icon.serialize()))
        (output / f'{symbol}.c').write_text(
            '#include "x70_bitmaps.h"\n'
            f'static const unsigned char {symbol}_gvff[] __attribute__((aligned(4))) = {{{data}}};\n'
            f'X70_BITMAP_RESOURCE({symbol}) = {{ X70_BITMAP_RESOURCE_MAGIC, '
            f'{width},{height},{symbol}_gvff,sizeof {symbol}_gvff }};\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, help='write the C resources')
    parser.add_argument('--preview', type=Path, help='write the LCD previews')
    args = parser.parse_args()
    if not args.out and not args.preview:
        parser.error('give --out or --preview')
    if args.out:
        generate(args.out)
    if args.preview:
        args.preview.mkdir(parents=True, exist_ok=True)
        for name in ICONS.values():
            preview(compile_svg(library_svg(name)), args.preview / (name + '.png'))
