#!/usr/bin/env python3
"""Shape & Aspect setting and Q value artwork as palette-aware GVFF resources.

Ratio values are set in the numerals drawn in icons/ratio_numerals.svg; no
firmware is read. Pictograms are drawn on the stock icon grid. Design notes:
aspect-ratio/docs/ICONS.md.
"""
import argparse
import math
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[4]
from tools.gvff import GVFF, Paint, PathRecord
from tools.gvff_from_svg import path_segments
import xml.etree.ElementTree as ET
from decomp.mods.lib.resources.plate_icon import aspect_motif, plate_icon, surround_motif

RATIOS = ('3_2', '4_3', '16_9', '37_20', '47_20', '239_100', '65_24', '17_6', '3_4', '1_1', '7_6', '5_4')
# Cinema ratios are set in hundredths over one, as the menus write them.
RATIO_TEXT = {'37_20': '1.85:1', '47_20': '2.35:1', '239_100': '2.39:1', '7_3': '21:9'}

NUMERALS = Path(__file__).resolve().parent / 'icons/ratio_numerals.svg'
NUMERAL_IDS = {**{str(d): f'numeral-{d}' for d in range(10)}, ':': 'numeral-colon', '.': 'numeral-point'}
# Digit ink spans y 0..24 in the numeral sheet. One scale keeps every ratio at
# the same height and baseline as the neighboring stock tiles.
DIGIT_TOP, DIGIT_BOTTOM = 0.0, 24.0
# Glyph ink 4.6..43.4; the 0.75-unit outline extends it to the stock rows 4..44.
VALUE_TOP, VALUE_BOTTOM = 4.6, 43.4
VALUE_TOP_INK, VALUE_BOTTOM_INK = 4.0, 44.0  # with the outline: stock rows
SCALE = (VALUE_BOTTOM - VALUE_TOP) / (DIGIT_BOTTOM - DIGIT_TOP)
GAP = 1.4  # ink-to-ink spacing between digits, in value units
COLON_GAP = 2.6  # either side of the colon; 65:24 fills the cell
# The Q value slot draws its resource unscaled from a fixed top-left origin
# (x 44, y 72 on the LCD, 9/8 horizontal stretch). An 80x48 cell with ink at
# y 4..44 lands on the stock values' 76..115 rows, centered in the tile.
VALUE_SIZE = (80, 48)

FILL, OUTLINE = 0x1901, 0x1900  # VG_NON_ZERO, VG_EVEN_ODD


def word(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


INK, ERASE = 0, 1  # paint indices: primary palette ink, background key


def path(segments, coordinates, rule=OUTLINE, stroke=None, fill=True, stroke_paint=INK):
    # Primary-palette ink fill and, optionally, a round-joined stroke
    # (stock glyph outline). An ERASE stroke paints the palette background:
    # the knockout stock badges such as DR400 use around their lettering.
    flags = (2 if fill else 0) | (1 if stroke is not None else 0)
    width, join, cap = (1.0, 0x1800, 0x1700) if stroke is None else (stroke, 0x1801, 0x1701)
    record = PathRecord([flags, 0, 1, stroke_paint, INK, 0x29a, rule, join, cap, word(width), word(10), 0, 0],
                        b'', b'', b'', 0)
    return record.with_geometry(segments, coordinates)


def rectangle(x, y, width, height):
    # Stock GVFF absolute MOVE/LINE/CLOSE and primary-palette black paint.
    return path(bytes((2, 4, 4, 4, 0)),
                [x, y, x + width, y, x + width, y + height, x, y + height])


def polygons(shapes, height, rule=OUTLINE):
    # Top-left authored polygons become one stock y-up path.
    segments, coordinates = [], []
    for points in shapes:
        segments += [2] + [4] * (len(points) - 1) + [0]
        for x, y in points:
            coordinates += [x, height - y]
    return path(bytes(segments), coordinates, rule)


def box(x, y, width, height):
    return [(x, y), (x + width, y), (x + width, y + height), (x, y + height)]


def ring(x, y, width, height, weight):
    # Even-odd outer and inner rectangles: an outline of the given weight.
    return [box(x, y, width, height),
            box(x + weight, y + weight, width - 2 * weight, height - 2 * weight)]


def clip(points, x0, y0, x1, y1):
    # Sutherland-Hodgman against an axis-aligned rectangle.
    for axis, bound, keep in ((0, x0, 1), (0, x1, -1), (1, y0, 1), (1, y1, -1)):
        inside = lambda p: (p[axis] - bound) * keep >= 0
        result = []
        for a, b in zip(points, points[1:] + points[:1]):
            if inside(a): result.append(a)
            if inside(a) != inside(b):
                t = (bound - a[axis]) / (b[axis] - a[axis])
                result.append((a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1])))
        points = result
        if not points: return []
    return points


def hatch(x, y, width, height, period=3.2, weight=1.4):
    # 45-degree stripes clipped to a band; the stock two-color palette has
    # no translucent ink, so hatching is the semi-transparent (50%) surround.
    stripes, start = [], x - height
    while start < x + width:
        stripe = [(start, y + height), (start + weight, y + height),
                  (start + weight + height, y), (start + height, y)]
        clipped = clip(stripe, x, y, x + width, y + height)
        if len(clipped) >= 3: stripes.append(clipped)
        start += period
    return stripes


def vector(paths, width, height):
    # Black and white are the stock palette translation keys: black becomes
    # the ink color, white the background (selected and unselected alike).
    paints = [Paint([0, 0x1b00, 0, 0, 0, word(1), 0, 0, 0])]
    if any(p.words[3] == ERASE or p.words[4] == ERASE for p in paths):
        paints.append(Paint([0, 0x1b00, word(1), word(1), word(1), word(1), 0, 0, 0]))
    header = struct.pack('<10I4f', 0x46465647, 0, 0x10002, 0, 56,
                         len(paths), len(paints), 0, 0x29a, 0, 0, height, width, 0)
    return GVFF(header, [], paints, paths)


def numeral_glyphs(source=NUMERALS, ids=NUMERAL_IDS):
    """(segments, top-left points) of each drawn glyph of an SVG sheet, keyed by character."""
    root = ET.parse(source).getroot()
    paths = {element.get('id'): element.get('d') for element in root
             if element.tag.rsplit('}', 1)[-1] == 'path'}
    glyphs = {}
    for char, key in ids.items():
        parsed = path_segments(paths[key])
        glyphs[char] = (bytes(segment for segment, _ in parsed),
                        [point for _, points in parsed for point in points])
    return glyphs


def place(parts, width, height):
    """Set (segments, points) parts on one row at the shared value height.

    Parts are already scaled; a row wider than the cell is condensed
    horizontally, as stock condenses long values (ISO 12800).
    """
    return vector([path(*row(parts, width, height), FILL, stroke=0.75 * SCALE)], width, height)


def row(parts, width, height):
    span = max(x for _, points in parts for x, _ in points)
    squeeze = min(1.0, (width - 2) / span)
    offset = (width - span * squeeze) / 2
    segments, coordinates = b'', []
    for glyph_segments, points in parts:
        segments += glyph_segments
        for x, y in points:
            coordinates += [x * squeeze + offset, height - y]
    # One nonzero path: overlapping glyph contours cannot seam.
    return segments, coordinates


def ratio_vector(ratio, glyphs):
    text = RATIO_TEXT.get(ratio, ratio.replace('_', ':'))
    parts, cursor = [], 0.0
    for index, char in enumerate(text):
        if index:
            cursor += COLON_GAP if ':' in text[index-1:index+1] else GAP
        segments, points = glyphs[char]
        left = min(p[0] for p in points)
        dy = 0.0
        if char == ':':
            # Center the colon on the digits' ink, as ratio labels are set.
            ys = [p[1] for p in points]
            dy = (DIGIT_TOP + DIGIT_BOTTOM - min(ys) - max(ys)) / 2
        moved = [((x - left) * SCALE + cursor, (y + dy - DIGIT_TOP) * SCALE + VALUE_TOP) for x, y in points]
        parts.append((segments, moved))
        cursor = max(p[0] for p in moved)
    # Fit this ratio's own ink to the value rows: flat-topped 1:1 must reach
    # the same rows as round 3:2 (the outline adds the same margin to both).
    ys = [y for _, points in parts for _, y in points]
    fit = (VALUE_BOTTOM - VALUE_TOP) / (max(ys) - min(ys))
    parts = [(segments, [(x * fit, (y - min(ys)) * fit + VALUE_TOP) for x, y in points])
             for segments, points in parts]
    width, height = VALUE_SIZE
    segments, coordinates = row(parts, width, height)
    # A badge in the ratio's own shape with the numerals cut out of it, as
    # stock DR400 is drawn: one even-odd path, so the numerals are holes that
    # show whatever is behind the tile. Painting them in the background key
    # instead fails wherever a theme maps that key to transparent (Q glass):
    # a transparent paint over the box leaves the box solid.
    _, (x0, y0, x1, y1) = ratio_box(ratio)
    xs, ys = coordinates[0::2], coordinates[1::2]
    scale = min((x1 - x0 - 2 * BOX_MARGIN) / (max(xs) - min(xs)),
                (y1 - y0 - 2 * BOX_MARGIN) / (max(ys) - min(ys)))
    mx, my = (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    cut = [x0, y0, x1, y0, x1, y1, x0, y1]
    for x, y in zip(xs, ys):
        cut += [(x - mx) * scale + cx, (y - my) * scale + cy]
    return vector([path(bytes((2, 4, 4, 4, 0)) + segments, cut, OUTLINE)], width, height)


# The ratio's own shape: at most as wide as the stock DR400 value (76 units
# of ink) and as tall as the value rows, centered on them.
BOX_MAX = (76.0, VALUE_BOTTOM_INK - VALUE_TOP_INK)
BOX_MARGIN = 3.0  # box edge to numeral ink


def ratio_box(ratio):
    across, down = (int(v) for v in ratio.split('_'))
    width = min(BOX_MAX[0], BOX_MAX[1] * across / down)
    height = width * down / across
    x = (VALUE_SIZE[0] - width) / 2
    y = (VALUE_TOP_INK + VALUE_BOTTOM_INK - height) / 2
    # GVFF y-up bounds of the box, for fitting the numerals.
    bounds = (x, VALUE_SIZE[1] - y - height, x + width, VALUE_SIZE[1] - y)
    return polygons([box(x, y, width, height)], VALUE_SIZE[1], FILL), bounds


# Picture frame shared by the Surround View values: a wide screen with the
# stock values' ink height, centered in the value cell.
FRAME = ((VALUE_SIZE[0] - 64.0) / 2, 4.0, 64.0, 40.0)  # square edges: the full 4..44 ink rows
FRAME_WEIGHT = 2.5
BAND = 8.0


def surround_value(style, size=VALUE_SIZE, frame=FRAME):
    """One Surround View pictogram: a screen whose outline, bands and stroke
    scale with its frame height (40 units in the Q value cell)."""
    width, height = size
    k = frame[3] / FRAME[3]
    weight, band = FRAME_WEIGHT * k, BAND * k
    fx, fy, fw, fh = frame
    x, y, w, h = fx + weight, fy + weight, fw - 2 * weight, fh - 2 * weight
    shapes = ring(*frame, weight)
    paths = []
    if style == 'black':
        shapes += [box(x, y, w, band), box(x, y + h - band, w, band)]
    elif style == 'semi_transparent':
        edge = 1.0 * k
        shapes += [box(x, y + band - edge, w, edge), box(x, y + h - band, w, edge)]
        stripes = (hatch(x, y, w, band - edge, 3.2 * k, 1.4 * k)
                   + hatch(x, y + h - band + edge, w, band - edge, 3.2 * k, 1.4 * k))
        paths.append(polygons(stripes, height, FILL))
    elif style == 'line':
        # The retained picture outlined inside the screen, surround left clear.
        inset = 4.5 * k
        shapes += ring(x + inset, y + band - 1.5 * k, w - 2 * inset, h - 2 * band + 3.0 * k, 2.0 * k)
    else:
        raise ValueError(style)
    return vector([polygons(shapes, height)] + paths, width, height)


# Menu-row icons fill the native icon-glyph box: a 40x30 cell (the row's
# icon slot by three quarters of it) with 39x30 ink, which draws at LCD
# 44x30 like the stock icon glyphs beside it. docs: mods/lib/menu/ICON-DESIGN.md
ICON_SIZE = (40, 30)
ICON_INK = (39.0, 30.0)

# Reflect across the frame axes. Rotating normalized coordinates by 90
# degrees in a landscape frame stretches squares into rectangles.
SPIRAL_POSITIONS = (
    ('bottom_left', 0, False, 1, True),
    ('bottom_right', 0, True, 1, False),
    ('top_left', 2, True, 3, False),
    ('top_right', 2, False, 3, True),
)


def aspect_identity():
    # The stock plate template with landscape and portrait frames crossing.
    return plate_icon(aspect_motif())


def surround_identity():
    # The stock plate template with a screen and its picture band.
    return plate_icon(surround_motif())


def golden_grid():
    # Native guideline glyphs occupy 44 LCD pixels horizontally (39 overlay
    # units at the panel's 9/8 horizontal stretch) and 30 pixels vertically.
    # Put the ink at the same origin as those glyphs; the old 32-unit square
    # was visibly narrower, despite sharing their popup text indentation.
    # GVFF y runs upward: the 30px frame occupies y=6..36.
    return vector([
        rectangle(0, 6, 39, 2), rectangle(0, 34, 39, 2),
        rectangle(0, 8, 2, 26), rectangle(37, 8, 2, 26),
        rectangle(15, 8, 1, 26), rectangle(23, 8, 1, 26),
        rectangle(2, 17, 35, 1), rectangle(2, 24, 35, 1),
    ], 40, 36)


def _golden_spiral_paths(width, height, rotation, mirror=False, left=0, bottom=0,
                         border=True):
    """Draw the square construction and connected quarter-circle spiral.

    Each quarter turn is one cubic, which every affine transform below maps
    exactly; its midpoint lies 0.027% of the radius off the circle. The
    dividers share one non-zero path, so their crossings stay filled."""
    # Keep the recursive squares golden until the final resource transform;
    # rounding the initial rectangle accumulates error in the inner turns.
    base_width = 640.0
    base_height = base_width / ((1 + math.sqrt(5)) / 2)
    x, y, w, h = 0.0, 0.0, base_width, base_height
    dividers, curve = [], []
    directions = ('right', 'top', 'left', 'bottom')

    if border:
        dividers.extend(((0, 0, base_width, 0),
                         (base_width, 0, base_width, base_height),
                         (base_width, base_height, 0, base_height),
                         (0, base_height, 0, 0)))

    for index in range(11):
        direction = directions[index % len(directions)]
        side = min(w, h)
        if direction == 'right':
            x0, y0, x1, y1 = x + w - side, y, x + w, y + h
            dividers.append((x0, y0, x0, y1))
            center, start, end = (x0, y0), 0, math.pi / 2
            w -= side
        elif direction == 'top':
            x0, y0, x1, y1 = x, y + h - side, x + w, y + h
            dividers.append((x0, y0, x1, y0))
            center, start, end = (x1, y0), math.pi / 2, math.pi
            h -= side
        elif direction == 'left':
            x0, y0, x1, y1 = x, y, x + side, y + h
            dividers.append((x1, y0, x1, y1))
            center, start, end = (x1, y1), math.pi, 3 * math.pi / 2
            x += side
            w -= side
        else:
            x0, y0, x1, y1 = x, y, x + w, y + side
            dividers.append((x0, y1, x1, y1))
            center, start, end = (x0, y1), -math.pi / 2, 0
            y += side
            h -= side

        on = lambda angle: (center[0] + side * math.cos(angle), center[1] + side * math.sin(angle))
        # Control points along the tangents: 4/3 tan(pi/8) of the radius.
        reach = side * 4 / 3 * math.tan(math.pi / 8)
        p0, p3 = on(start), on(end)
        if not curve:
            curve.append(p0)
        curve.extend(((p0[0] - reach * math.sin(start), p0[1] + reach * math.cos(start)),
                      (p3[0] + reach * math.sin(end), p3[1] - reach * math.cos(end)), p3))
        if min(w, h) < 3:
            break

    def transform(point):
        u, v = point[0] / base_width, point[1] / base_height
        if mirror:
            u = 1 - u
        for _ in range(rotation % 4):
            u, v = v, 1 - u
        return left + u * width, bottom + v * height

    bars = []
    for x0, y0, x1, y1 in dividers:
        (x0, y0), (x1, y1) = transform((x0, y0)), transform((x1, y1))
        if abs(x1 - x0) < abs(y1 - y0):
            x, y, w, h = x0 - 0.65, min(y0, y1), 1.3, abs(y1 - y0)
        else:
            x, y, w, h = min(x0, x1), y0 - 0.65, abs(x1 - x0), 1.3
        bars.append([(x, y), (x + w, y), (x + w, y + h), (x, y + h)])
    items = [] if not bars else [path(bytes((2, 4, 4, 4, 0)) * len(bars),
                                      [c for bar in bars for point in bar for c in point], FILL)]
    points = [transform(point) for point in curve]
    segments = bytes((2,)) + bytes((12,)) * ((len(points) - 1) // 3)
    coordinates = [coordinate for point in points for coordinate in point]
    items.append(path(segments, coordinates, OUTLINE, stroke=1.5, fill=False))
    return items


def golden_spiral_icon(rotation, mirror=False):
    width, height = 40, 36
    frame = [rectangle(0, 6, 39, 2), rectangle(0, 34, 39, 2),
             rectangle(0, 8, 2, 26), rectangle(37, 8, 2, 26)]
    frame.extend(_golden_spiral_paths(35, 22, rotation, mirror, left=2, bottom=7,
                                      border=False))
    return vector(frame, width, height)


def golden_spiral_guide(width, height, rotation=0, mirror=False):
    return vector(_golden_spiral_paths(width, height, rotation, mirror), width, height)


def dynamic_symmetry_eyes(width, height):
    """The four eyes: each corner's perpendicular foot on the other diagonal."""
    diagonal = width * width + height * height
    xs = (width * height * height / diagonal, width - width * height * height / diagonal)
    ys = (height ** 3 / diagonal, height - height ** 3 / diagonal)
    return [(x, y) for y in ys for x in xs]


def dynamic_symmetry_lines(width, height):
    """Diagonals, reciprocals and eye lines of a physical width x height frame.

    Each reciprocal runs from a corner, perpendicular to the diagonal that
    does not pass through it, to the far long side. Vertical and horizontal
    lines pass through the eyes. Top-left origin, y down.
    """
    near = (height * height / width, height) if width >= height else (width, width * width / height)
    far = (width - near[0], height - near[1])
    (x0, y0), (x1, _), (_, y1), _ = dynamic_symmetry_eyes(width, height)
    return [((0, 0), (width, height)), ((width, 0), (0, height)),
            ((0, 0), near), ((width, 0), (far[0], near[1])),
            ((0, height), (near[0], far[1])), ((width, height), far),
            ((x0, 0), (x0, height)), ((x1, 0), (x1, height)),
            ((0, y0), (width, y0)), ((0, y1), (width, y1))]


# Menu-row guide icons share this screen: a 39x30 frame, 2 units thick, whose
# 35x26 interior draws 9/8 wider on the LCD.
GUIDE_ICON = (40, 36)


def guide_icon_frame():
    return [rectangle(0, 6, 39, 2), rectangle(0, 34, 39, 2),
            rectangle(0, 8, 2, 26), rectangle(37, 8, 2, 26)]


def guideline_none_icon():
    # A screen with no guide in it.
    return vector(guide_icon_frame(), *GUIDE_ICON)


def guideline_grid_icon(columns, rows):
    # The stock GRID 9 and GRID 24 guides: equal divisions of the frame's
    # 35x26 interior (x 2..37, y 8..34), drawn with the GOLDEN RATIO lines.
    items = guide_icon_frame()
    items += [rectangle(2 + 35 * k / columns - 0.5, 8, 1, 26) for k in range(1, columns)]
    items += [rectangle(2, 8 + 26 * k / rows - 0.5, 35, 1) for k in range(1, rows)]
    return vector(items, *GUIDE_ICON)


def guideline_hd_icon():
    # HD FRAMING: the 16:9 band of the 3:2 frame, letterboxed. The interior
    # is 35 units wide (39.4 LCD pixels at 9/8), so the band is 39.4 * 9 / 16
    # high; the strips outside it are filled so the band reads at icon size.
    band = 35 * 9 / 8 * 9 / 16
    strip = (26 - band) / 2 + 1
    return vector(guide_icon_frame() + [rectangle(2, 8, 35, strip), rectangle(2, 34 - strip, 35, strip)],
                  *GUIDE_ICON)


def dynamic_symmetry_icon():
    # Right angles are solved in LCD pixels and X is converted back.
    width, height = GUIDE_ICON
    left, top, inner_w, inner_h = 2, 2, 35, 26
    physical = (inner_w * 9 / 8, inner_h)
    point = lambda x, y: (left + x * 8 / 9, height - (top + y))
    segments, coordinates = b'', []
    for start, end in dynamic_symmetry_lines(*physical):
        segments += bytes((2, 4))
        coordinates += [*point(*start), *point(*end)]
    dots = []
    for cx, cy in dynamic_symmetry_eyes(*physical):
        radius = 2.4
        dots.append([point(cx + radius * math.cos(a * math.pi / 4), cy + radius * math.sin(a * math.pi / 4))
                     for a in range(8)])
    items = guide_icon_frame()
    items.append(path(segments, coordinates, OUTLINE, stroke=1.0, fill=False))
    # polygons() flips top-left y itself; points here are already y-up.
    items.append(polygons([[(x, height - y) for x, y in dot] for dot in dots], height, FILL))
    return vector(items, width, height)


# Corner, then the landscape canvas's rotation and mirror, then the portrait canvas's.
SPIRAL_CORNERS = (
    ('bottom_left', 0, False, 1, True),
    # Reflect across the frame axes. Rotating normalized coordinates by
    # 90 degrees in a landscape frame stretches squares into rectangles.
    ('bottom_right', 0, True, 1, False),
    ('top_left', 2, True, 3, False),
    ('top_right', 2, False, 3, True),
)


def resources():
    glyphs = numeral_glyphs()
    items = [('shape_golden_icon', golden_grid()),
             ('shape_aspect_icon', aspect_identity()),
             ('shape_surround_icon', surround_identity()),
             ('shape_dynamic_symmetry_icon', dynamic_symmetry_icon()),
             ('shape_guideline_none_icon', guideline_none_icon()),
             ('shape_guideline_grid9_icon', guideline_grid_icon(3, 3)),
             ('shape_guideline_grid24_icon', guideline_grid_icon(6, 4)),
             ('shape_guideline_hd_icon', guideline_hd_icon())]
    for name, landscape_rotation, landscape_mirror, _portrait_rotation, _portrait_mirror in SPIRAL_CORNERS:
        items.append(('shape_golden_spiral_' + name + '_icon',
                      golden_spiral_icon(landscape_rotation, landscape_mirror)))
    items += [('shape_aspect_' + ratio + '_icon', ratio_vector(ratio, glyphs)) for ratio in RATIOS]
    for style in ('black', 'semi_transparent', 'line'):
        items.append(('shape_surround_' + style + '_icon', surround_value(style)))
        # Menu-row value: the same pictogram in the native icon-glyph cell.
        items.append(('shape_surround_' + style + '_row', surround_value(
            style, ICON_SIZE, (0.0, 0.0) + ICON_INK)))
    return items


def generate(out, drawn=None):
    out.mkdir(parents=True, exist_ok=True)
    for name, vector in resources() if drawn is None else drawn:
        width, height = (int(value) for value in vector.size)
        blob = vector.serialize()
        assert GVFF.parse(blob).serialize() == blob
        (out/(name+'.c')).write_text(
            '#include "x70_bitmaps.h"\n'
            'static const unsigned char '+name+'_gvff[] __attribute__((aligned(4))) = {'
            + ','.join(str(value) for value in blob) + '};\n'
            'X70_BITMAP_RESOURCE('+name+') = { X70_BITMAP_RESOURCE_MAGIC, '
            f'{width},{height},'+name+'_gvff,sizeof '+name+'_gvff };\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', required=True, type=Path)
    generate(parser.parse_args().out)
