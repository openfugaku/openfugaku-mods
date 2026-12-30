#!/usr/bin/env python3
"""Generate artwork.c: MF SNAP FOCUS Q tile values as GVFF.

Snap focus has one mark, a solid triangle into a stop bar. It is the setting
icon (menu row, Q tile title, Q/Fn assignment lists) and leads every Q
value, as it leads the live-view badge (tools/snap_focus_assets.py).
Distances are set in our own drawn glyphs: lib/framing's ratio numerals
(digits and '.') and this mod's icons/value_letters.svg ('m', 'H', OFF), on
the value rows of lib/menu/ICON-DESIGN.md: numerals condense to fit, the
smaller 'm' keeps its width so its legs stay apart. No firmware is read.
INF is an infinity sign stroked at the numerals' weight; HYPERFOCAL is the
stock H beside it, as the badge reads "H 2.2m".

Run by the build through assets.json ("generate"): writes into --out.
"""
import argparse
import math
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
from tools.gvff import GVFF
from decomp.mods.lib.framing import icons
from decomp.mods.lib.framing.icons import FILL, SCALE, VALUE_SIZE, VALUE_TOP, VALUE_BOTTOM, DIGIT_TOP, DIGIT_BOTTOM, path, vector

# Option identities and texts, in menu.c's order.
DISTANCES = (('0_3m', '0.3m'), ('1m', '1m'), ('1_5m', '1.5m'), ('2m', '2m'), ('2_5m', '2.5m'),
             ('3_5m', '3.5m'), ('5m', '5m'))
LETTERS = HERE / 'icons/value_letters.svg'
LETTER_IDS = {'m': 'letter-m', 'H': 'letter-H', 'OFF': 'word-OFF'}
OUTLINE_WIDTH = 0.75 * SCALE    # the numerals' outline at the value scale
INFINITY_WEIGHT = 5.4           # stroke matching the scaled numeral stems with their outline
SPACING = 3.2                   # glyph ink to ink, clear of both outlines
UNIT = 0.72                     # 'm' height beside the number, on its baseline
MARK_WIDTH, MARK_GAP = 15.0, 4.0
WIDTH, HEIGHT = VALUE_SIZE
ICON_SIZE = (40, 30)
BASELINE = (DIGIT_BOTTOM - DIGIT_TOP) * SCALE + VALUE_TOP


def mark(x, center_y, width, height, cell_height):
    """The snap mark: a solid triangle into a stop bar."""
    bar, gap = width * 0.24, width * 0.107
    top = center_y - height / 2
    tip = x + width - bar - gap
    shapes = [[(x, top), (tip, center_y), (x, top + height)], icons.box(x + width - bar, top, bar, height)]
    return icons.polygons(shapes, cell_height, FILL)


def glyph_row(text, glyphs):
    """Drawn glyphs side by side at the value scale, top-left points; 'm' is
    set smaller on the numerals' baseline."""
    parts, cursor = [], 0.0
    for index, char in enumerate(text):
        if index:
            cursor += SPACING
        segments, points = glyphs[char]
        left = min(x for x, _ in points)
        k = SCALE * (UNIT if char == 'm' else 1)
        moved = [((x - left) * SCALE + cursor if char == 'm' else (x - left) * k + cursor,
                  BASELINE - (DIGIT_BOTTOM - y) * k) for x, y in points]
        parts.append((segments, moved))
        cursor = max(x for x, _ in moved)
    return parts


def filled(parts):
    segments, coordinates = b'', []
    for glyph_segments, points in parts:
        segments += glyph_segments
        coordinates += [c for x, y in points for c in (x, HEIGHT - y)]
    return path(segments, coordinates, FILL, stroke=OUTLINE_WIDTH)


def infinity(left, center_y, width, height):
    """Stroked lemniscate of Bernoulli filling width x height of ink."""
    a = (width - INFINITY_WEIGHT) / 2
    stretch = (height - INFINITY_WEIGHT) / (a / math.sqrt(2))
    points = []
    for step in range(64):
        t = 2 * math.pi * step / 64
        d = 1 + math.sin(t) ** 2
        points.append((left + width / 2 + a * math.cos(t) / d,
                       center_y + stretch * a * math.sin(t) * math.cos(t) / d))
    segments = bytes([2] + [4] * (len(points) - 1) + [0])
    return path(segments, [c for x, y in points for c in (x, HEIGHT - y)], FILL,
                stroke=INFINITY_WEIGHT, fill=False)


def marked(squeezed, fixed, fixed_width, draw_fixed):
    """Mark, then `squeezed` glyph parts condensed into the room left beside
    the mark and the uncondensed trailing part."""
    span = max(x for _, points in squeezed for x, _ in points) if squeezed else 0.0
    trailing = (SPACING + fixed_width) if fixed_width and squeezed else fixed_width
    room = WIDTH - 2 - MARK_WIDTH - MARK_GAP - trailing
    squeeze = min(1.0, room / span) if span else 1.0
    left = (WIDTH - (MARK_WIDTH + MARK_GAP + span * squeeze + trailing)) / 2
    x = left + MARK_WIDTH + MARK_GAP
    parts = [(segments, [(px * squeeze + x, py) for px, py in points]) for segments, points in squeezed]
    paths = [mark(left, (VALUE_TOP + VALUE_BOTTOM) / 2, MARK_WIDTH, 22.0, HEIGHT)]
    if parts:
        paths.append(filled(parts))
    if fixed_width:
        paths.append(draw_fixed(x + span * squeeze + (trailing - fixed_width)))
    return vector(paths, WIDTH, HEIGHT)


def distance(text, glyphs):
    number, unit = glyph_row(text[:-1], glyphs), glyph_row('m', glyphs)
    unit_width = max(x for _, points in unit for x, _ in points)
    return marked(number, unit, unit_width,
                  lambda x: filled([(s, [(px + x, py) for px, py in p]) for s, p in unit]))


def off_value(glyphs):
    segments, points = glyphs['OFF']
    xs, ys = [x for x, _ in points], [y for _, y in points]
    k = (VALUE_BOTTOM - VALUE_TOP) / (max(ys) - min(ys))
    word = [(segments, [((x - min(xs)) * k, (y - min(ys)) * k + VALUE_TOP) for x, y in points])]
    return marked(word, None, 0, None)


def infinity_value():
    middle = (VALUE_TOP + VALUE_BOTTOM) / 2
    return marked([], None, 54.0, lambda x: infinity(x, middle, 54.0, VALUE_BOTTOM - VALUE_TOP + 1.2))


def hyperfocal(glyphs):
    letter = glyph_row('H', glyphs)
    middle = (VALUE_TOP + VALUE_BOTTOM) / 2
    return marked(letter, None, 34.0, lambda x: infinity(x, middle, 34.0, 22))


def value_glyphs():
    return {**icons.numeral_glyphs(), **icons.numeral_glyphs(LETTERS, LETTER_IDS)}


def resources():
    glyphs = value_glyphs()
    items = [('snap_q_off', off_value(glyphs))]
    items += [('snap_q_' + key, distance(text, glyphs)) for key, text in DISTANCES]
    items += [('snap_q_inf', infinity_value()), ('snap_q_hyperfocal', hyperfocal(glyphs))]
    return items


def generate(out):
    out.mkdir(parents=True, exist_ok=True)
    lines = ['/* Generated by artwork.py; do not edit. MF SNAP FOCUS icon and Q values. */',
             '#include "x70_bitmaps.h"']
    for name, value in resources():
        width, height = (int(v) for v in value.size)
        blob = value.serialize()
        assert GVFF.parse(blob).serialize() == blob
        lines += ['static const unsigned char ' + name + '_gvff[] __attribute__((aligned(4))) = {'
                  + ','.join(str(b) for b in blob) + '};',
                  'X70_BITMAP_RESOURCE(' + name + ') = { X70_BITMAP_RESOURCE_MAGIC, '
                  f'{width},{height},' + name + '_gvff,sizeof ' + name + '_gvff };']
    (out/'artwork.c').write_text('\n'.join(lines) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', required=True, type=Path)
    generate(parser.parse_args().out)
