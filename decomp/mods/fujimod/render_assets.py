#!/usr/bin/env python3
"""Render the FujiMod footer word and font (assets/) from the pixel font below.

The build turns these PNGs into C through decomp/tools/modassets.py
(assets.json). Rerun only when the font, its scales or the word change:

  assets/brand.png       the FujiMod wordmark at BRAND_SCALE, white with alpha coverage
  assets/glyphs.png      the detail font sheet at DETAIL_SCALE, white with alpha coverage
  assets/glyphs.json     {"height", "width", "glyphs": [{"ch", "x", "width", "advance"}]}
  assets/baselines.json  {"brand", "detail"}: baseline rows of brand.png and glyphs.png

    .venv/bin/python decomp/mods/fujimod/render_assets.py          # rewrite
    .venv/bin/python decomp/mods/fujimod/render_assets.py --check  # compare only
    .venv/bin/python decomp/mods/fujimod/render_assets.py --mockup BACKGROUND.png OUT.png
"""
import argparse
from io import BytesIO
import json
from pathlib import Path
import sys

from PIL import Image

HERE = Path(__file__).resolve().parent
OUT = HERE/'assets'

BRAND_SCALE = 2              # 22 px caps: the stock BACK badge letters are 20
BRAND_BASELINE = 11          # wordmark rows above the baseline (caps and ascenders)
DETAIL_SCALE = 2             # 14 px caps
FONT_HEIGHT = 9              # 7 rows above the baseline, 2 descender rows
BASELINE = 7
SPACE_ADVANCE = 3

# The FujiMod wordmark: hand-drawn pixel script, slanted, thick downstrokes
# and thin joins; rows 0..10 sit on the baseline, 11..13 are the j's descender.
WORDMARK = [
    '....#########.................##......##.............##',
    '...#....##....................##......##.............##',
    '..#.....##............##..##..###....###.............##',
    '.......##....................###....###.............##.',
    '.......##....................##.#..#.##.............##.',
    '....######..##..##...##..##..##.#..#.##....#####.#####.',
    '.......##...##..##..###..##..##..##..##...##..#.##..##.',
    '......##...##..##..###.###..##..##..##...##..#.##..##..',
    '.....#.....##..##.#.##.###..##......##...##..#.##..##..',
    '#....#.....##..##.#.###.##..##......##..###..#.##..##..',
    '.####.......###.##..##..###.##.......###..###...#######',
    '...................##..................................',
    '...............#...#...................................',
    '................###....................................',
]

# 5x7 pixel font, drawn for this footer. Rows top to bottom; a glyph with
# 9 rows has descenders. Each glyph is trimmed to its inked columns and
# advances by its width + 1 (proportional). Drawn at whole-number scales so
# every font pixel stays a sharp square on the LCD.
FONT = {
    'a': ['.....', '.....', '.###.', '....#', '.####', '#...#', '.####'],
    'b': ['#....', '#....', '#.##.', '##..#', '#...#', '#...#', '####.'],
    'c': ['.....', '.....', '.###.', '#....', '#....', '#...#', '.###.'],
    'd': ['....#', '....#', '.##.#', '#..##', '#...#', '#...#', '.####'],
    'e': ['.....', '.....', '.###.', '#...#', '#####', '#....', '.###.'],
    'f': ['..##.', '.#..#', '.#...', '###..', '.#...', '.#...', '.#...'],
    'g': ['.....', '.....', '.####', '#...#', '#...#', '#...#', '.####', '....#', '.###.'],
    'h': ['#....', '#....', '#.##.', '##..#', '#...#', '#...#', '#...#'],
    'i': ['.#', '..', '##', '.#', '.#', '.#', '.#'],
    'j': ['..#', '...', '.##', '..#', '..#', '..#', '..#', '#.#', '.#.'],
    'k': ['#...', '#...', '#..#', '#.#.', '##..', '#.#.', '#..#'],
    'l': ['##.', '.#.', '.#.', '.#.', '.#.', '.#.', '..#'],
    'm': ['.....', '.....', '##.#.', '#.#.#', '#.#.#', '#.#.#', '#.#.#'],
    'n': ['.....', '.....', '#.##.', '##..#', '#...#', '#...#', '#...#'],
    'o': ['.....', '.....', '.###.', '#...#', '#...#', '#...#', '.###.'],
    'p': ['.....', '.....', '#.##.', '##..#', '#...#', '#...#', '####.', '#....', '#....'],
    'r': ['....', '....', '#.##', '##..', '#...', '#...', '#...'],
    's': ['....', '....', '.###', '#...', '.##.', '...#', '###.'],
    't': ['.#..', '.#..', '###.', '.#..', '.#..', '.#.#', '..#.'],
    'y': ['.....', '.....', '#...#', '#...#', '#...#', '#...#', '.####', '....#', '.###.'],
    'u': ['.....', '.....', '#...#', '#...#', '#...#', '#..##', '.##.#'],
    'w': ['.....', '.....', '#...#', '#...#', '#.#.#', '#.#.#', '.#.#.'],
    'A': ['.###.', '#...#', '#...#', '#####', '#...#', '#...#', '#...#'],
    'E': ['#####', '#....', '#....', '####.', '#....', '#....', '#####'],
    'Q': ['.###.', '#...#', '#...#', '#...#', '#.#.#', '#..#.', '.##.#'],
    'S': ['.####', '#....', '#....', '.###.', '....#', '....#', '####.'],
    'T': ['#####', '..#..', '..#..', '..#..', '..#..', '..#..', '..#..'],
    'X': ['#...#', '#...#', '.#.#.', '..#..', '.#.#.', '#...#', '#...#'],
    'F': ['####', '#...', '#...', '###.', '#...', '#...', '#...'],
    'G': ['.###.', '#...#', '#....', '#..##', '#...#', '#...#', '.###.'],
    'H': ['#...#', '#...#', '#...#', '#####', '#...#', '#...#', '#...#'],
    'I': ['###', '.#.', '.#.', '.#.', '.#.', '.#.', '###'],
    'M': ['#...#', '##.##', '#.#.#', '#.#.#', '#...#', '#...#', '#...#'],
    'P': ['####.', '#...#', '#...#', '####.', '#....', '#....', '#....'],
    '0': ['.###.', '#...#', '#..##', '#.#.#', '##..#', '#...#', '.###.'],
    '1': ['.#.', '##.', '.#.', '.#.', '.#.', '.#.', '###'],
    '2': ['.###.', '#...#', '....#', '...#.', '..#..', '.#...', '#####'],
    '3': ['#####', '...#.', '..#..', '...#.', '....#', '#...#', '.###.'],
    '4': ['...#.', '..##.', '.#.#.', '#..#.', '#####', '...#.', '...#.'],
    '5': ['#####', '#....', '####.', '....#', '....#', '#...#', '.###.'],
    '6': ['..##.', '.#...', '#....', '####.', '#...#', '#...#', '.###.'],
    '7': ['#####', '....#', '...#.', '..#..', '.#...', '.#...', '.#...'],
    '8': ['.###.', '#...#', '#...#', '.###.', '#...#', '#...#', '.###.'],
    '9': ['.###.', '#...#', '#...#', '.####', '....#', '...#.', '.##..'],
    '@': ['.###.', '#...#', '#.###', '#.#.#', '#.###', '#....', '.###.'],
    ':': ['.', '.', '#', '.', '.', '.', '#'],
    '/': ['...#', '...#', '..#.', '.##.', '.#..', '#...', '#...'],
    '.': ['.', '.', '.', '.', '.', '.', '#'],
    '-': ['...', '...', '...', '###', '...', '...', '...'],
    'q': ['.....', '.....', '.####', '#...#', '#...#', '#...#', '.####', '....#', '....#'],
    'v': ['.....', '.....', '#...#', '#...#', '#...#', '.#.#.', '..#..'],
    'x': ['.....', '.....', '#...#', '.#.#.', '..#..', '.#.#.', '#...#'],
    'z': ['.....', '.....', '#####', '...#.', '..#..', '.#...', '#####'],
    'B': ['####.', '#...#', '#...#', '####.', '#...#', '#...#', '####.'],
    'C': ['.###.', '#...#', '#....', '#....', '#....', '#...#', '.###.'],
    'D': ['####.', '#...#', '#...#', '#...#', '#...#', '#...#', '####.'],
    'J': ['..###', '...#.', '...#.', '...#.', '...#.', '#..#.', '.##..'],
    'K': ['#...#', '#..#.', '#.#..', '##...', '#.#..', '#..#.', '#...#'],
    'L': ['#....', '#....', '#....', '#....', '#....', '#....', '#####'],
    'N': ['#...#', '##..#', '#.#.#', '#..##', '#...#', '#...#', '#...#'],
    'O': ['.###.', '#...#', '#...#', '#...#', '#...#', '#...#', '.###.'],
    'R': ['####.', '#...#', '#...#', '####.', '#.#..', '#..#.', '#...#'],
    'U': ['#...#', '#...#', '#...#', '#...#', '#...#', '#...#', '.###.'],
    'V': ['#...#', '#...#', '#...#', '#...#', '#...#', '.#.#.', '..#..'],
    'W': ['#...#', '#...#', '#...#', '#.#.#', '#.#.#', '##.##', '#...#'],
    'Y': ['#...#', '#...#', '.#.#.', '..#..', '..#..', '..#..', '..#..'],
    'Z': ['#####', '....#', '...#.', '..#..', '.#...', '#....', '#####'],
    '+': ['.....', '..#..', '..#..', '#####', '..#..', '..#..', '.....'],
}


# Letters only a community builder's username needs. The image generator leaves
# them out of every build that does not show one (gen_rle_assets.py).
USERNAME_ONLY = 'qvxzBCDJKLNORUVWYZ'


def glyph_rows(ch):
    rows = FONT[ch]
    width = len(rows[0])
    if any(len(row) != width for row in rows) or len(rows) not in (7, FONT_HEIGHT):
        raise ValueError(f'glyph {ch!r} is not rectangular')
    return rows + ['.' * width] * (FONT_HEIGHT - len(rows))


def text_image(text, scale):
    """White-with-alpha image of text at 1x, scaled by whole pixels."""
    width = sum(len(FONT[ch][0]) + 1 if ch != ' ' else SPACE_ADVANCE for ch in text) - 1
    image = Image.new('RGBA', (width, FONT_HEIGHT), (255, 255, 255, 0))
    x = 0
    for ch in text:
        if ch == ' ':
            x += SPACE_ADVANCE
            continue
        for y, row in enumerate(glyph_rows(ch)):
            for dx, cell in enumerate(row):
                if cell == '#':
                    image.putpixel((x + dx, y), (255, 255, 255, 255))
        x += len(FONT[ch][0]) + 1
    return image.resize((width * scale, FONT_HEIGHT * scale), Image.NEAREST)


def wordmark():
    """White-with-alpha image of WORDMARK at BRAND_SCALE."""
    width = len(WORDMARK[0])
    if any(len(row) != width for row in WORDMARK):
        raise ValueError('WORDMARK rows differ in width')
    image = Image.new('RGBA', (width, len(WORDMARK)), (255, 255, 255, 0))
    for y, row in enumerate(WORDMARK):
        for x, cell in enumerate(row):
            if cell == '#':
                image.putpixel((x, y), (255, 255, 255, 255))
    return image.resize((width * BRAND_SCALE, len(WORDMARK) * BRAND_SCALE), Image.NEAREST)


def font_sheet():
    """(white-with-alpha sheet at DETAIL_SCALE, glyph metrics list)."""
    s = DETAIL_SCALE
    glyphs, cells, x = [], [], 0
    for ch in FONT:
        image = text_image(ch, s)
        cells.append((x, image))
        glyphs.append(dict(ch=ch, x=x, width=image.width, advance=image.width + s))
        x += image.width + s
    glyphs.append(dict(ch=' ', x=x, width=1, advance=SPACE_ADVANCE * s))
    sheet = Image.new('RGBA', (x + 1, FONT_HEIGHT * s), (255, 255, 255, 0))
    for at, image in cells:
        sheet.paste(image, (at, 0))
    return sheet, glyphs


def render():
    """{file name: bytes} of every input."""
    def png(image):
        buffer = BytesIO()
        image.save(buffer, format='PNG', optimize=True)
        return buffer.getvalue()
    sheet, glyphs = font_sheet()
    baselines = dict(brand=BRAND_BASELINE * BRAND_SCALE, detail=BASELINE * DETAIL_SCALE)
    return {
        'brand.png': png(wordmark()),
        'baselines.json': (json.dumps(baselines) + '\n').encode(),
        'glyphs.png': png(sheet),
        'glyphs.json': (json.dumps(dict(height=sheet.height, width=sheet.width, glyphs=glyphs), indent=1) + '\n').encode(),
    }


def matches_asset(path, rendered):
    if not path.is_file():
        return False
    if path.suffix != '.png':
        return path.read_bytes() == rendered
    # The build consumes decoded RGBA pixels. PNG compressors can encode
    # identical pixels differently across hosts.
    try:
        with Image.open(path) as stored, Image.open(BytesIO(rendered)) as fresh:
            return (stored.format == fresh.format and stored.mode == fresh.mode
                    and stored.size == fresh.size and stored.n_frames == fresh.n_frames
                    and stored.tobytes() == fresh.tobytes() and stored.info == fresh.info)
    except OSError:
        return False


def mockup(background, out, lines, word_color=(255, 255, 255, 255), detail_color=(255, 255, 255, 255)):
    """The footer as the generated C places it (footer_layout.py), drawn from
    the assets as lib/osd-image draws them, over an LCD capture."""
    from decomp.mods.fujimod.footer_layout import layout, text_width
    canvas = Image.open(background).convert('RGBA')
    sheet, metrics = font_sheet()
    word = wordmark()
    glyphs = {g['ch']: g for g in metrics}

    def tint(image, color):
        tinted = Image.new('RGBA', image.size, color)
        tinted.putalpha(image.getchannel('A'))
        return tinted
    placed = layout([text_width(line, glyphs) for line in lines], word.width,
                    BRAND_BASELINE * BRAND_SCALE, BASELINE * DETAIL_SCALE)
    canvas.alpha_composite(tint(word, word_color), placed['brand'])
    sheet = tint(sheet, detail_color)
    for line, (x, y) in zip(lines, placed['lines']):
        for ch in line:
            g = glyphs[ch]
            canvas.alpha_composite(sheet.crop((g['x'], 0, g['x'] + g['width'], sheet.height)), (x, y))
            x += g['advance']
    canvas.save(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('--check', action='store_true', help='fail if assets/ differs from a fresh render')
    parser.add_argument('--mockup', nargs=2, metavar=('BACKGROUND', 'OUT'))
    args = parser.parse_args()
    if args.mockup:
        from decomp.mods.fujimod.gen_build_info import build_info
        mockup(*args.mockup, build_info('X70', '1.10')['lines'])
        return
    files = render()
    if args.check:
        stale = [name for name, data in files.items() if not matches_asset(OUT/name, data)]
        if stale:
            sys.exit('stale or missing: ' + ', '.join(stale) + f'; rerun {Path(__file__).name}')
        print(f'assets/ up to date ({len(files)} files)')
        return
    OUT.mkdir(exist_ok=True)
    for name, data in files.items():
        (OUT/name).write_bytes(data)
        print(f'wrote assets/{name} ({len(data)} bytes)')


if __name__ == '__main__':
    main()
