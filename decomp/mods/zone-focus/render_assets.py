#!/usr/bin/env python3
"""Render the zone-focus readout glyph sheet (assets/) with Pillow's bundled font.

gen_font.py turns assets/glyphs.png and assets/glyphs.json into C; rerun
both only when the design changes. The sheet is white with alpha coverage;
zone_font.c tints it as it draws. The bundled font keeps the output independent of host fonts, but a
different Pillow release may render slightly different coverage.

    .venv/bin/python decomp/mods/zone-focus/render_assets.py          # rewrite
    .venv/bin/python decomp/mods/zone-focus/render_assets.py --check  # compare only
"""
import argparse
from io import BytesIO
import json
from pathlib import Path
import sys

from PIL import Image, ImageDraw, ImageFont

OUT = Path(__file__).resolve().parent / 'assets'
TEXT_GLYPHS = '0123456789.mftHYPERFOCAL'
HEIGHT, BASELINE, SIZE = 20, 16, 19
SPACING = 2             # px between glyphs
WORD_SPACE = 6          # advance of ' '
SS = 4                  # supersampling of the drawn symbols
SYMBOLS = '>-~'         # '>' pointer, '-' range dash, '~' infinity sign


def symbol(ch):
    """A drawn symbol as an L-mode coverage image."""
    sizes = {'>': (9, 12), '-': (9, 3), '~': (18, 10)}
    width, height = sizes[ch]
    big = Image.new('L', (width * SS, height * SS), 0)
    draw = ImageDraw.Draw(big)
    if ch == '>':
        draw.polygon([(0, 0), (width * SS, height * SS / 2), (0, height * SS)], fill=255)
    elif ch == '-':
        draw.rectangle((0, 0, width * SS, height * SS), fill=255)
    else:
        stroke = int(2.2 * SS)
        half = width * SS // 2
        for left in (0, half - 2 * SS):
            draw.ellipse((left, 0, left + half + 2 * SS - 1, height * SS - 1), outline=255, width=stroke)
    return big.resize((width, height), Image.BOX)


def render():
    font = ImageFont.load_default(SIZE)
    glyphs = []
    cells = []
    for ch in TEXT_GLYPHS + SYMBOLS + ' ':
        if ch == ' ':
            cells.append((ch, None, WORD_SPACE))
            continue
        if ch in SYMBOLS:
            cover = symbol(ch)
            top = {'>': BASELINE - 12, '-': BASELINE - 8, '~': BASELINE - 11}[ch]
        else:
            probe = Image.new('L', (SIZE * 3, SIZE * 3), 0)
            ImageDraw.Draw(probe).text((SIZE, SIZE * 2), ch, font=font, fill=255, anchor='ls')
            box = probe.getbbox()
            cover = probe.crop((box[0], SIZE * 2 - BASELINE, box[2], SIZE * 2 - BASELINE + HEIGHT))
            top = 0
        cells.append((ch, (cover, top), cover.width + SPACING))
    width = sum(c[1][0].width + 1 for c in cells if c[1])
    sheet = Image.new('L', (width, HEIGHT), 0)
    x = 0
    for ch, item, advance in cells:
        if item is None:
            glyphs.append(dict(ch=ch, x=x, width=0, advance=advance))
            continue
        cover, top = item
        sheet.paste(cover, (x, top))
        glyphs.append(dict(ch=ch, x=x, width=cover.width, advance=advance))
        x += cover.width + 1
    rgba = Image.merge('RGBA', [Image.new('L', sheet.size, 255)] * 3 + [sheet])
    buffer = BytesIO()
    rgba.save(buffer, format='PNG', optimize=True)
    meta = dict(height=HEIGHT, width=width, glyphs=glyphs)
    return {'glyphs.png': buffer.getvalue(), 'glyphs.json': (json.dumps(meta, indent=1) + '\n').encode()}


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('--check', action='store_true', help='fail if assets/ differs from a fresh render')
    args = parser.parse_args()
    files = render()
    if args.check:
        stale = [n for n, d in files.items() if not (OUT / n).is_file() or (OUT / n).read_bytes() != d]
        if stale:
            sys.exit('stale or missing: ' + ', '.join(stale))
        print(f'assets/ up to date ({len(files)} files)')
        return
    OUT.mkdir(exist_ok=True)
    for name, data in files.items():
        (OUT / name).write_bytes(data)
    print(f'wrote {len(files)} files to {OUT}')


if __name__ == '__main__':
    main()
