#!/usr/bin/env python3
"""NOISE REDUCTION Q artwork: each level's short value, original letters.

Each letter is a union of solid strokes on a 40-unit cap grid with 6-unit
stems, matching the stock F weight. Every solid is normalized to one winding,
so overlapping strokes fill by the nonzero rule. The two lines are left-aligned
in the part of the stock 80x48 Q cell the tile shows, at the jpeg-max rows (ink
4..44), at one scale per icon that fits the wider line.
Palette selection belongs to the renderer.
"""
import argparse
import math
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[5]
from tools.gvff import GVFF, Paint, PathRecord

CELL_WIDTH, CELL_HEIGHT = 80, 48
CAP, STEM, GAP = 40, 6, 4
SCALE = 17.5 / CAP
LINE_TOPS = (4.25, 26.25)
LEFT, VISIBLE_WIDTH = 4, 50
SINGLE_CAP = 32                   # one-line values match the stock value height


def word(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def rect(x0, y0, x1, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


def bar(start, end, width=STEM):
    """A straight stroke with square ends, as a quadrilateral."""
    (x0, y0), (x1, y1) = start, end
    dx, dy = x1 - x0, y1 - y0
    length = math.hypot(dx, dy)
    nx, ny = -dy / length * width / 2, dx / length * width / 2
    return [(x0 + nx, y0 + ny), (x1 + nx, y1 + ny), (x1 - nx, y1 - ny), (x0 - nx, y0 - ny)]


def solid(points):
    """Wind every solid the same way, so overlaps add under nonzero fill."""
    area = sum(x0 * y1 - x1 * y0 for (x0, y0), (x1, y1) in zip(points, points[1:] + points[:1]))
    return points if area > 0 else points[::-1]


# Letter: (advance width, solids). Coordinates are top-left, cap height 40.
LETTERS = {
    'A': (29, [bar((3, 40), (13, 2)), bar((26, 40), (16, 2)), rect(8, 24, 21, 30)]),
    'C': (26, [rect(0, 0, 6, 40), rect(6, 0, 26, 6), rect(6, 34, 26, 40)]),
    'E': (20, [rect(0, 0, 6, 40), rect(0, 0, 20, 6), rect(0, 17, 16, 23), rect(0, 34, 20, 40)]),
    'K': (24, [rect(0, 0, 6, 40), bar((4, 24), (23, 0)), bar((11, 17), (24, 40))]),
    'F': (18, [rect(0, 0, 6, 40), rect(0, 0, 18, 6), rect(0, 17, 14, 23)]),
    'L': (20, [rect(0, 0, 6, 40), rect(0, 34, 20, 40)]),
    'M': (30, [rect(0, 0, 6, 40), rect(24, 0, 30, 40),
               bar((3, 0), (15, 28)), bar((27, 0), (15, 28))]),
    'N': (24, [rect(0, 0, 6, 40), rect(18, 0, 24, 40), bar((3, 0), (21, 40))]),
    'O': (26, [rect(0, 0, 26, 6), rect(0, 34, 26, 40), rect(0, 0, 6, 40), rect(20, 0, 26, 40)]),
    'P': (26, [rect(0, 0, 6, 40), rect(6, 0, 20, 6), rect(20, 6, 26, 18), rect(6, 17, 20, 23)]),
    'R': (26, [rect(0, 0, 6, 40), rect(6, 0, 20, 6), rect(20, 6, 26, 18),
               rect(6, 17, 20, 23), bar((13, 22), (25, 40))]),
    'S': (24, [rect(0, 0, 24, 6), rect(0, 0, 6, 23), rect(0, 17, 24, 23), rect(18, 17, 24, 40),
               rect(0, 34, 24, 40)]),
    'U': (26, [rect(0, 0, 6, 40), rect(20, 0, 26, 40), rect(0, 34, 26, 40)]),
    'W': (34, [bar((3, 0), (9, 40)), bar((9, 40), (17, 12)),
               bar((17, 12), (25, 40)), bar((25, 40), (31, 0))]),
    'Y': (28, [bar((3, 0), (14, 22)), bar((25, 0), (14, 22)), rect(11, 20, 17, 40)]),
}

# Each level's value beside the NR badge, as the SHOOTING MENU row shows it
# (exr2/rows.c, *_value), one line per noise_reduction key.
WORDS = {
    'luma_off': ('LNR',),
    'color_low': ('CNR',),
    'speckle': ('SNR',),
    'off': ('OFF',),
}


def line_width(text):
    return sum(LETTERS[ch][0] for ch in text) + GAP * (len(text) - 1)


def glyph_paths(text, left, top, scale=SCALE):
    """One path per letter; each keeps its strokes in cell coordinates."""
    paths = []
    cursor = left
    for ch in text:
        width, solids = LETTERS[ch]
        segments, coordinates = [], []
        for points in solids:
            points = solid(points)
            segments += [2] + [4] * (len(points) - 1) + [0]
            for x, y in points:
                # OpenVG coordinates: y grows upward from the cell's bottom.
                coordinates += [cursor + x * scale, CELL_HEIGHT - (top + y * scale)]
        # VG_NON_ZERO: overlapping strokes of one letter must fill, not cancel.
        words = [3, 0, 1, 0, 0, 0x29a, 0x1901, 0x1801, 0x1701, word(.5), word(10), 0, 0]
        paths.append(PathRecord(words, b'', b'', b'', 0).with_geometry(segments, coordinates))
        cursor += (width + GAP) * scale
    return paths


def wordmark(*lines):
    paths = []
    # The Q tile shows the cell's left part beside the NR badge, where stock
    # draws its value: left-align after a badge gap and fit the widest line.
    # One line reads with the badge ("NR OFF") at the stock value's height.
    widest = max(line_width(text) for text in lines)
    if len(lines) == 1:
        scale = min(SINGLE_CAP / CAP, VISIBLE_WIDTH / widest)
        tops = ((CELL_HEIGHT - CAP * scale) / 2,)
    else:
        scale = min(SCALE, VISIBLE_WIDTH / widest)
        tops = LINE_TOPS
    for text, top in zip(lines, tops):
        paths += glyph_paths(text, LEFT, top, scale)
    header = struct.pack('<10I4f', 0x46465647, 0, 0x10002, 0, 56,
                         1, 1, 0, 0x29a, 0, 0, CELL_HEIGHT, CELL_WIDTH, 0)
    paint = Paint([0, 0x1b00, 0, 0, 0, word(1), 0, 0, 0])
    return GVFF(header, [], [paint], paths)


def resources():
    return {f'noise_reduction_q_{level}': wordmark(*words) for level, words in WORDS.items()}


def generate(out):
    out.mkdir(parents=True, exist_ok=True)
    for name, vector in resources().items():
        blob = vector.serialize()
        assert GVFF.parse(blob).serialize() == blob
        width, height = (int(v) for v in vector.size)
        (out / (name + '.generated.c')).write_text(
            '/* Generated by menu-stock-choices/noise/icons.py. */\n#include "x70_bitmaps.h"\n'
            'static const unsigned char ' + name + '_gvff[] __attribute__((aligned(4))) = {'
            + ','.join(str(v) for v in blob) + '};\n'
            'X70_BITMAP_RESOURCE(' + name + ') = { X70_BITMAP_RESOURCE_MAGIC, '
            + f'{width},{height},' + name + '_gvff,sizeof ' + name + '_gvff };\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', required=True, type=Path)
    generate(parser.parse_args().out)
