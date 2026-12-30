"""Film icons compiled from our own SVG artwork in icons/.

Each icons/SLUG-STYLE.svg holds two paths: `plate` (fill white), the tile
behind the icon, and `canister` (fill black, even-odd), the film canister and
strip with the lettering cut through it. tools.gvff_from_svg compiles the
geometry and keyed_icon assigns the three palette keys every film icon uses,
so the renderer recolors them like other film artwork: key 0 outline, key 1
canister ink, key 2 plate. Nothing here reads firmware.
"""
from pathlib import Path

DIRECTORY = Path(__file__).resolve().parent
ROOT = DIRECTORY.parents[3]
from tools.gvff import GVFF
from tools.gvff_from_svg import compile_svg, keyed_icon

ICONS = DIRECTORY / 'icons'
SIZES = {'picker': (36, 36), 'q': (80, 48)}
# X-Processor Pro menus also draw a badge: the I.Q. picker's list column and row
# value, with the canister left in a wide record cell.
BADGE_SIZE = (150, 42)
STYLE_SIZES = dict(SIZES, badge=BADGE_SIZE)
# Every film the generators give our artwork, in a stable order.
SLUGS = ['eterna', 'classic-neg', 'bleach-bypass', 'nostalgic-neg', 'reala-ace',
         'acros', 'acros-ye', 'acros-r', 'acros-g', 'custom', 'new', 'neutral', 'leica-x',
         'monochrome', 'mono-ye', 'mono-r', 'mono-g', 'pro-neg-hi', 'pro-neg-std']


def path(slug, style):
    return ICONS / f'{slug}-{style}.svg'


def compile_icon(slug, style):
    """(width, height, GVFF bytes) of one film icon."""
    vector = compile_svg(path(slug, style))
    if tuple(int(v) for v in vector.size) != STYLE_SIZES[style]:
        raise ValueError(f'{slug}-{style}: expected {STYLE_SIZES[style]}, got {vector.size}')
    if len(vector.paths) != 2:
        raise ValueError(f'{slug}-{style}: expected plate and canister paths')
    width, height = STYLE_SIZES[style]
    return width, height, keyed_icon(vector).serialize()


def generate(slugs=SLUGS):
    """{(slug, style): (width, height, GVFF bytes)}."""
    return {(slug, style): compile_icon(slug, style) for slug in slugs for style in SIZES}


if __name__ == '__main__':
    import argparse
    from tools.gvff import render
    parser = argparse.ArgumentParser(description='Render every film icon for review.')
    parser.add_argument('--preview', required=True, type=Path)
    parser.add_argument('--scale', type=int, default=8)
    args = parser.parse_args()
    args.preview.mkdir(parents=True, exist_ok=True)
    for (slug, style), (_, _, blob) in generate().items():
        render(GVFF.parse(blob), args.preview / f'{slug}-{style}.png', scale=args.scale,
               background=(40, 40, 40, 255))
