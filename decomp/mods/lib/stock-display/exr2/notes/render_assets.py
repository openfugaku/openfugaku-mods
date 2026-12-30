#!/usr/bin/env python3
"""Render the counter and notice font (assets/glyphs.png, assets/glyphs.json).

A 5x7 pixel face drawn at 3x, white with alpha coverage (assets.json tints it).
Only the characters the counter and notices use. Deterministic: no host fonts.

    .venv/bin/python decomp/mods/lib/stock-display/exr2/notes/render_assets.py          # rewrite
    .venv/bin/python decomp/mods/lib/stock-display/exr2/notes/render_assets.py --check  # compare only
"""
import argparse
import json
from io import BytesIO
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
OUT = HERE / 'assets'
SCALE = 3
ADVANCE = 6 * SCALE
SPACE = 4 * SCALE
FACE = {
    '0': '01110 10001 10011 10101 11001 10001 01110',
    '1': '00100 01100 00100 00100 00100 00100 01110',
    '2': '01110 10001 00001 00010 00100 01000 11111',
    '3': '11110 00001 00001 01110 00001 00001 11110',
    '4': '00010 00110 01010 10010 11111 00010 00010',
    '5': '11111 10000 11110 00001 00001 10001 01110',
    '6': '00110 01000 10000 11110 10001 10001 01110',
    '7': '11111 00001 00010 00100 01000 01000 01000',
    '8': '01110 10001 10001 01110 10001 10001 01110',
    '9': '01110 10001 10001 01111 00001 00010 01100',
    ':': '00000 00100 00100 00000 00100 00100 00000',
    'A': '01110 10001 10001 11111 10001 10001 10001',
    'C': '01110 10001 10000 10000 10000 10001 01110',
    'D': '11110 10001 10001 10001 10001 10001 11110',
    'E': '11111 10000 10000 11110 10000 10000 11111',
    'F': '11111 10000 10000 11110 10000 10000 10000',
    'G': '01110 10001 10000 10111 10001 10001 01111',
    'I': '01110 00100 00100 00100 00100 00100 01110',
    'L': '10000 10000 10000 10000 10000 10000 11111',
    'M': '10001 11011 10101 10101 10001 10001 10001',
    'N': '10001 11001 10101 10011 10001 10001 10001',
    'O': '01110 10001 10001 10001 10001 10001 01110',
    'P': '11110 10001 10001 11110 10000 10000 10000',
    'R': '11110 10001 10001 11110 10100 10010 10001',
    'S': '01111 10000 10000 01110 00001 00001 11110',
    'T': '11111 00100 00100 00100 00100 00100 00100',
    'U': '10001 10001 10001 10001 10001 10001 01110',
    'W': '10001 10001 10001 10101 10101 11011 10001',
    'Y': '10001 10001 01010 00100 00100 00100 00100',
    ' ': '00000 00000 00000 00000 00000 00000 00000',
}


def render():
    chars = sorted(FACE)
    cell = 5 * SCALE
    height = 7 * SCALE
    image = Image.new('RGBA', (cell * len(chars), height), (255, 255, 255, 0))
    glyphs = []
    for index, char in enumerate(chars):
        rows = FACE[char].split()
        assert len(rows) == 7 and all(len(row) == 5 for row in rows), char
        for y, row in enumerate(rows):
            for x, bit in enumerate(row):
                if bit == '1':
                    for dy in range(SCALE):
                        for dx in range(SCALE):
                            image.putpixel((index * cell + x * SCALE + dx, y * SCALE + dy), (255, 255, 255, 255))
        glyphs.append(dict(ch=char, x=index * cell, width=cell, advance=SPACE if char == ' ' else ADVANCE))
    png = BytesIO()
    image.save(png, format='PNG', optimize=True)
    meta = json.dumps(dict(height=height, width=cell * len(chars), glyphs=glyphs), indent=1) + '\n'
    return {'glyphs.png': png.getvalue(), 'glyphs.json': meta.encode()}


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    files = render()
    if args.check:
        stale = [name for name, data in files.items() if not (OUT / name).is_file() or (OUT / name).read_bytes() != data]
        if stale:
            raise SystemExit('stale or missing: ' + ', '.join(stale))
        return
    OUT.mkdir(exist_ok=True)
    for name, data in files.items():
        (OUT / name).write_bytes(data)


if __name__ == '__main__':
    main()
