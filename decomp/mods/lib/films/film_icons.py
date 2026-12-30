"""X70-style film icons for films the X70 has no artwork for.

Each icon starts from an X70 1.10 stock film icon (its own catalog bytes,
read from the hash-pinned ELF): the canister body, sprocket holes, paints and
outline are kept, and only the letters change. The template's ink is
evaluated as OpenVG even-odd geometry to find the letter holes; the old
letters' subpaths are dropped and the new letters are cut out of the body, so the result keeps the stock
size, palette keys, outline weight and pixel style in every place stock
draws a film icon (picker strip, menu row value, Q tile, recipe rows).

Letters follow the stock single-letter glyphs (B, V, S): bold sans capitals
filling the stock letter box, with subscripts in the stock subscript notch
(MONOCHROME + R/Ye/G). Geometry is authored top-left, y down.
"""
import math
import struct
from pathlib import Path

import shapely
from shapely import affinity
from shapely.geometry import LineString, Point, Polygon, box

ROOT = Path(__file__).resolve().parents[4]
from tools.gvff import COORD_COUNTS, GVFF, catalog

# Stock X70 1.10 film artwork used as templates: (picker 36x36, Q 80x48).
MONOCHROME = (0xff000426, 0xff00057e)
MONOCHROME_R = (0xff000424, 0xff00057c)
MONOCHROME_YE = (0xff000425, 0xff00057d)
MONOCHROME_G = (0xff000423, 0xff00057b)
CUBIC_STEPS = 8
SIMPLIFY = 0.04          # units; well below one LCD pixel


def _bezier(p0, p1, p2, p3):
    for k in range(1, CUBIC_STEPS + 1):
        t = k / CUBIC_STEPS
        u = 1 - t
        yield tuple(u**3 * a + 3 * u * u * t * b + 3 * u * t * t * c + t**3 * d
                    for a, b, c, d in zip(p0, p1, p2, p3))


def _rings(path):
    """Flattened subpaths in top-left (y down) units."""
    coords = path.coordinates
    rings, at, ring = [], 0, None
    for segment in path.segments:
        values = coords[at:at + COORD_COUNTS[segment]]
        at += COORD_COUNTS[segment]
        points = [(values[i], -values[i + 1]) for i in range(0, len(values), 2)]
        if segment == 2:
            ring = points
            rings.append(ring)
        elif segment == 4:
            ring.extend(points)
        elif segment == 12:
            ring.extend(_bezier(ring[-1], *points))
        elif segment != 0:
            raise ValueError(f'unsupported segment {segment}')
    return rings


def _even_odd(path):
    geometry = Polygon()
    for ring in _rings(path):
        if len(ring) >= 3:
            geometry = geometry.symmetric_difference(Polygon(ring).buffer(0))
    return geometry


def _bounds(ring):
    xs, ys = [x for x, _ in ring], [y for _, y in ring]
    return min(xs), min(ys), max(xs), max(ys)


def _parts(geometry):
    if geometry.is_empty:
        return []
    return list(geometry.geoms) if hasattr(geometry, 'geoms') else [geometry]


def _signed_area(points):
    return sum(x0 * y1 - x1 * y0 for (x0, y0), (x1, y1) in zip(points, points[1:] + points[:1])) / 2


class Template:
    """One stock film icon: its subpaths, letter boxes and canister record."""

    def __init__(self, firmware, key, strict=True, entries=None):
        entry = (catalog(firmware) if entries is None else entries)[key]
        self.vector = GVFF.parse(entry.read(firmware))
        self.width, self.height = (int(v) for v in self.vector.size)
        background, *ink_paths = self.vector.paths
        if background.segments != bytes([2, 4, 4, 4, 0]):
            raise ValueError(f'{key:#x}: unexpected background record')
        if strict and any(p.words[4] != ink_paths[-1].words[4] for p in ink_paths):
            raise ValueError(f'{key:#x}: ink paths use different paints')
        self.record = max(ink_paths, key=lambda p: len(p.segments))
        # The main letter is the large hole left of the sprockets.
        ink = shapely.union_all([_even_odd(p) for p in ink_paths])
        body = shapely.union_all([Polygon(part.exterior) for part in _parts(ink)])
        holes = [part for part in _parts(body.difference(ink).buffer(-1e-3).buffer(1e-3))
                 if part.area > (self.width / 18) ** 2 * 1.5 and part.centroid.x < self.width * 0.42]
        if not holes:
            raise ValueError(f'{key:#x}: no main letter')
        self.main = shapely.union_all(holes).bounds
        # A subscript is drawn by the subpaths in the notch at the lower right.
        notch = [_bounds(ring) for path in ink_paths for ring in _rings(path)
                 if min(x for x, _ in ring) >= 0.6 * self.width and min(y for _, y in ring) >= 0.45 * self.height]
        self.sub = (min(b[0] for b in notch), min(b[1] for b in notch),
                    max(b[2] for b in notch), max(b[3] for b in notch)) if notch else None

    def icon(self, main=None, sub=None):
        """GVFF with the main and/or subscript letters replaced.

        Stock subpaths are kept verbatim (cubic canister corners included)
        except those of a replaced letter. A new letter joins the path that
        held the old one, wound like the old one, so both the even-odd and
        nonzero fill rules of the stock templates draw it the same way."""
        replaced = [(bounds, letter) for bounds, letter in ((self.main, main), (self.sub, sub))
                    if letter is not None]

        def owner(ring):
            x0, y0, x1, y1 = _bounds(ring)
            for index, ((bx0, by0, bx1, by1), _) in enumerate(replaced):
                if bx0 - 0.6 <= x0 and x1 <= bx1 + 0.6 and by0 - 0.6 <= y0 and y1 <= by1 + 0.6:
                    return index
            return None

        # Each letter joins the path holding its largest old subpath (the
        # outline; stock Q templates draw counters as separate paths).
        home = {}
        for path in self.vector.paths[1:]:
            for ring in _rings(path):
                index = owner(ring)
                x0, y0, x1, y1 = _bounds(ring)
                if index is not None and (x1 - x0) * (y1 - y0) > home.get(index, (0, None))[0]:
                    home[index] = ((x1 - x0) * (y1 - y0), path)
        records, placed = [], set()
        for path in self.vector.paths[1:]:
            pieces, coords, at = [], path.coordinates, 0
            for segment in path.segments:
                values = list(coords[at:at + COORD_COUNTS[segment]])
                at += COORD_COUNTS[segment]
                if segment == 2:
                    pieces.append([[], []])
                pieces[-1][0].append(segment)
                pieces[-1][1].extend(values)
            segments, coordinates, letters, outer = [], [], [], None
            for (segs, values), ring in zip(pieces, _rings(path)):
                index = owner(ring)
                if index is None:
                    segments += segs
                    coordinates += values
                    if outer is None or abs(_signed_area(ring)) > abs(_signed_area(outer)):
                        outer = ring
                elif home[index][1] is path and index not in placed:
                    letters.append(index)
                    placed.add(index)
            for index in letters:
                # Inside a kept contour the letter is a hole: wind it against
                # that contour. On its own path it is filled: any winding.
                holed = outer is not None and Polygon(outer).buffer(0.01).contains(replaced[index][1])
                exterior_sign = -math.copysign(1, _signed_area(outer)) if holed else 1
                for part in _parts(replaced[index][1].simplify(SIMPLIFY)):
                    for number, ring in enumerate([part.exterior, *part.interiors]):
                        points = list(ring.coords)[:-1]
                        sign = exterior_sign if number == 0 else -exterior_sign
                        if math.copysign(1, _signed_area(points)) != sign:
                            points.reverse()
                        segments += [2] + [4] * (len(points) - 1) + [0]
                        coordinates += [v for x, y in points for v in (x, -y)]
            if segments:
                records.append(path.with_geometry(bytes(segments), coordinates))
        if placed != set(range(len(replaced))):
            raise ValueError('a replaced letter has no stock subpaths')
        vector = GVFF(self.vector.header, [], self.vector.paints, [self.vector.paths[0], *records])
        blob = vector.serialize()
        if GVFF.parse(blob).serialize() != blob:
            raise ValueError('film icon does not round-trip')
        return blob


# Letters fill a box (x0, y0, x1, y1) like the stock capitals.

def letter_e(x0, y0, x1, y1):
    h = y1 - y0
    stem, bar = 0.25 * h, 0.21 * h
    middle = y0 + (h - bar) / 2
    return shapely.union_all([box(x0, y0, x0 + stem, y1), box(x0, y0, x1, y0 + bar),
                              box(x0, middle, x1 - 0.08 * (x1 - x0), middle + bar),
                              box(x0, y1 - bar, x1, y1)])


def _intersect(a, b, c, d):
    (x1, y1), (x2, y2), (x3, y3), (x4, y4) = a, b, c, d
    det = (x1 - x2) * (y3 - y4) - (y1 - y2) * (x3 - x4)
    t = ((x1 - x3) * (y3 - y4) - (y1 - y3) * (x3 - x4)) / det
    return x1 + t * (x2 - x1), y1 + t * (y2 - y1)


def letter_a(x0, y0, x1, y1):
    w, h = x1 - x0, y1 - y0
    xm, apex, leg = (x0 + x1) / 2, 0.15 * w, 0.30 * w
    left, right = (x0, y1), (x1, y1)
    top_left, top_right = (xm - apex, y0), (xm + apex, y0)
    inner = _intersect((x0 + leg, y1), (xm - apex + leg, y0), (x1 - leg, y1), (xm + apex - leg, y0))
    outline = Polygon([left, top_left, top_right, right, (x1 - leg, y1), inner, (x0 + leg, y1)])
    hull = Polygon([left, top_left, top_right, right])
    bar_top = y0 + 0.60 * h
    bar = box(x0, bar_top, x1, bar_top + 0.18 * h).intersection(hull)
    return outline.union(bar)


def letter_b(x0, y0, x1, y1):
    w, h = x1 - x0, y1 - y0
    stroke = 0.24 * h
    middle = y0 + 0.47 * h

    def bowl(top, bottom, right):
        radius = min((bottom - top) / 2, right - x0) * 0.95
        outer = box(x0 + radius, top + radius, right - radius, bottom - radius).buffer(radius, quad_segs=8)
        outer = outer.union(box(x0, top, x0 + radius, bottom))
        inner_radius = max(radius - stroke, 0.3)
        inner = box(x0 + stroke + inner_radius, top + stroke + inner_radius,
                    right - stroke - inner_radius, bottom - stroke - inner_radius).buffer(inner_radius, quad_segs=8)
        inner = inner.union(box(x0 + stroke, top + stroke, x0 + stroke + inner_radius, bottom - stroke))
        return outer.difference(inner)

    return shapely.union_all([box(x0, y0, x0 + stroke, y1),
                              bowl(y0, middle + stroke / 2, x1 - 0.07 * w),
                              bowl(middle - stroke / 2, y1, x1)])


def letter_l(x0, y0, x1, y1):
    h = y1 - y0
    stem, bar = 0.25 * h, 0.21 * h
    return box(x0, y0, x0 + stem, y1).union(box(x0, y1 - bar, x1, y1))


def letter_x(x0, y0, x1, y1):
    h = y1 - y0
    stroke = 0.26 * h
    return shapely.union_all([LineString([(x0, y0), (x1, y1)]).buffer(stroke / 2, cap_style='square'),
                              LineString([(x0, y1), (x1, y0)]).buffer(stroke / 2, cap_style='square')
                              ]).intersection(box(x0, y0, x1, y1))


def letter_m(x0, y0, x1, y1):
    """A clean M: two stems and a V whose arms are parallel to its underside."""
    w, h = x1 - x0, y1 - y0
    stem = 0.20 * h
    xm = (x0 + x1) / 2
    top = 0.50 * h                      # depth of the notch between the peaks
    slope = top / (xm - x0 - stem)
    under = top + 0.20 * h              # underside tip
    side = under - slope * (xm - x0 - stem)
    return Polygon([(x0, y1), (x0, y0), (x0 + stem, y0), (xm, y0 + top), (x1 - stem, y0), (x1, y0), (x1, y1),
                    (x1 - stem, y1), (x1 - stem, y0 + max(side, 0.1 * h)), (xm, y0 + under),
                    (x0 + stem, y0 + max(side, 0.1 * h)), (x0 + stem, y1)])


def letter_pn(x0, y0, x1, y1):
    """PRO Neg.: P and N side by side in the stock capital's box."""
    w, h = x1 - x0, y1 - y0
    gap = 0.06 * w
    pw = (w - gap) / 2
    stroke = 0.105 * h
    px1 = x0 + pw
    mid = y0 + 0.56 * h
    c = 0.15 * pw
    outer = Polygon([(x0, y0), (px1 - c, y0), (px1, y0 + c), (px1, mid - c), (px1 - c, mid), (x0, mid)])
    inner = Polygon([(x0 + stroke, y0 + stroke), (px1 - stroke - c / 2, y0 + stroke), (px1 - stroke, y0 + stroke + c / 2),
                     (px1 - stroke, mid - stroke - c / 2), (px1 - stroke - c / 2, mid - stroke), (x0 + stroke, mid - stroke)])
    letter_p = box(x0, y0, x0 + stroke, y1).union(outer.difference(inner))
    nx0 = px1 + gap
    diag = LineString([(nx0 + stroke / 2, y0), (x1 - stroke / 2, y1)]).buffer(stroke * 0.6, cap_style='flat')
    letter_n = shapely.union_all([box(nx0, y0, nx0 + stroke, y1), box(x1 - stroke, y0, x1, y1),
                                  diag.intersection(box(nx0, y0, x1, y1))])
    return letter_p.union(letter_n)


def identity(x0, y0, x1, y1):
    """Neutral: a straight input-to-output transfer line, no film curve."""
    h = y1 - y0
    line = LineString([(x0, y1), (x1, y0)]).buffer(0.13 * h, cap_style='square')
    return line.intersection(box(x0, y0, x1, y1))


def star(x0, y0, x1, y1):
    """Card film: a six-point star, as the card-film artwork has always used."""
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    outer = min(x1 - x0, y1 - y0) / 2
    return Polygon([(cx + (outer if k % 2 == 0 else outer / 2) * math.cos(math.pi / 2 - k * math.pi / 6),
                     cy - (outer if k % 2 == 0 else outer / 2) * math.sin(math.pi / 2 - k * math.pi / 6))
                    for k in range(12)])


def plus(x0, y0, x1, y1):
    """NEW FILM: a plus."""
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    arm, bar = min(x1 - x0, y1 - y0) / 2, 0.12 * (y1 - y0)
    return box(cx - arm, cy - bar, cx + arm, cy + bar).union(box(cx - bar, cy - arm, cx + bar, cy + arm))


# Card-film art (2026-11-13): PORTRA 400 K+P, SUPERIA 400 S+4,
# CINESTILL 800T C+T, KODAK GOLD 200 K+G. Main letters fill the stock B box; subs fill the stock notch, upright,
# stroked like stock's Cc / Lx.
ARC = 24            # points per half circle; simplified later (film_icons.SIMPLIFY)


def _arc(cx, cy, rx, ry, start, end, steps=ARC):
    """Points on an ellipse, angles in degrees, y down, counter-clockwise on screen when end > start."""
    n = max(2, int(abs(end - start) / 180 * steps))
    return [(cx + rx * math.cos(math.radians(start + (end - start) * k / n)),
             cy - ry * math.sin(math.radians(start + (end - start) * k / n))) for k in range(n + 1)]


def _ellipse_ring(cx, cy, rx, ry, stroke):
    outer = affinity.scale(Point(cx, cy).buffer(1, quad_segs=16), rx, ry)
    inner = affinity.scale(Point(cx, cy).buffer(1, quad_segs=16), max(rx - stroke, 0.2), max(ry - stroke, 0.2))
    return outer.difference(inner)


def letter_p(x0, y0, x1, y1):
    """P: the stock B's stem with one bowl, a little taller than half."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.24 * h
    bottom = y0 + 0.60 * h
    radius = (bottom - y0) / 2
    right = x1 - 0.05 * w
    outer = box(x0, y0, right - radius, bottom).union(Point(right - radius, y0 + radius).buffer(radius, quad_segs=12))
    ir = radius - stroke
    inner = box(x0 + stroke, y0 + stroke, right - radius, bottom - stroke).union(
        Point(right - radius, y0 + radius).buffer(max(ir, 0.3), quad_segs=12))
    return box(x0, y0, x0 + stroke, y1).union(outer.difference(inner)).intersection(box(x0, y0, x1, y1))


def letter_s(x0, y0, x1, y1):
    """S: two stacked arcs on a centre line, stroked like the stock capitals."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.22 * h
    rx = (w - stroke) / 2
    ry = (h - stroke) / 4
    cx = (x0 + x1) / 2
    top = y0 + stroke / 2 + ry
    low = y1 - stroke / 2 - ry
    line = _arc(cx, top, rx, ry, 20, 270) + _arc(cx, low, rx, ry, 90, -160)[1:]
    return LineString(line).buffer(stroke / 2, cap_style='flat', join_style='round').intersection(box(x0, y0, x1, y1))


def letter_g(x0, y0, x1, y1):
    """G: an open ring with a bar into the bowl and a short spur."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.22 * h
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    rx, ry = w / 2, h / 2
    ring = _ellipse_ring(cx, cy, rx, ry, stroke)
    # Open the upper right: a wedge from 8 to 62 degrees (y up).
    wedge = Polygon([(cx, cy), *_arc(cx, cy, 3 * w, 3 * h, 8, 62, 12)])
    ring = ring.difference(wedge)
    bar = box(cx + 0.02 * w, cy - 0.02 * h, x1, cy - 0.02 * h + 0.8 * stroke)
    return ring.union(bar).intersection(box(x0, y0, x1, y1))



def digit_4(x0, y0, x1, y1):
    """4 (subscript): diagonal, bar and stem, closed top like a printed 4."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.26 * h
    stem_x = x1 - stroke - 0.12 * w
    bar_y = y0 + 0.58 * h
    diagonal = Polygon([(stem_x, y0), (stem_x + stroke, y0), (stem_x + stroke, y0 + stroke),
                        (x0 + 1.45 * stroke, bar_y), (x0, bar_y + stroke * 0.15), (x0, bar_y)])
    return shapely.union_all([box(stem_x, y0, stem_x + stroke, y1), box(x0, bar_y, x1, bar_y + stroke),
                              diagonal.buffer(0)]).intersection(box(x0, y0, x1, y1))



def digit_1(x0, y0, x1, y1):
    """1 (LUT film C1): a stem right of centre with a flag to the upper left, stroked like digit_4."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.26 * h
    stem_x = x0 + 0.62 * w - stroke / 2
    flag = Polygon([(stem_x, y0), (stem_x + stroke, y0), (stem_x + stroke, y0 + 0.9 * stroke),
                    (x0 + 0.08 * w, y0 + 0.30 * h + stroke * 0.55), (x0 + 0.08 * w, y0 + 0.30 * h - stroke * 0.45)])
    return box(stem_x, y0, stem_x + stroke, y1).union(flag.buffer(0)).intersection(box(x0, y0, x1, y1))


def _stroked(points, stroke, x0, y0, x1, y1):
    return LineString(points).buffer(stroke / 2, cap_style='flat', join_style='round').intersection(box(x0, y0, x1, y1))


def digit_2(x0, y0, x1, y1):
    """2: a top arc, a diagonal to the lower left and a foot bar."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.24 * h
    rx, ry = (w - stroke) / 2, 0.24 * h
    cx, top = (x0 + x1) / 2, y0 + stroke / 2 + ry
    line = _arc(cx, top, rx, ry, 165, -30) + [(x0 + stroke / 2, y1 - stroke)]
    return _stroked(line, stroke, x0, y0, x1, y1).union(box(x0, y1 - stroke, x1, y1))


def digit_3(x0, y0, x1, y1):
    """3: two arcs open to the left, meeting at the middle."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.22 * h
    rx = (w - stroke) / 2
    ry = (h - stroke) / 4
    cx = (x0 + x1) / 2
    top = y0 + stroke / 2 + ry
    low = y1 - stroke / 2 - ry
    return shapely.union_all([_stroked(_arc(cx, top, rx, ry, 160, -90), stroke, x0, y0, x1, y1),
                              _stroked(_arc(cx, low, rx, ry, 90, -160), stroke, x0, y0, x1, y1)])


def digit_5(x0, y0, x1, y1):
    """5: a top bar, a short left stem and a bowl open to the left."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.22 * h
    stem = x0 + 0.06 * w
    rx, ry = (w - stroke) / 2, 0.29 * h
    cx, low = (x0 + x1) / 2, y1 - stroke / 2 - ry
    bowl = _arc(cx, low, rx, ry, 145, -150)
    return shapely.union_all([box(stem, y0, x1, y0 + stroke), box(stem, y0, stem + stroke, low - 0.35 * ry),
                              Polygon([(stem, low - 0.35 * ry - 0.01), (stem + stroke, low - 0.35 * ry - 0.01),
                                       bowl[0], (bowl[0][0], bowl[0][1] - stroke)]).buffer(0),
                              _stroked(bowl, stroke, x0, y0, x1, y1)]).intersection(box(x0, y0, x1, y1))


def digit_6(x0, y0, x1, y1):
    """6: a closed lower bowl and a stroke rising from its left to the upper right."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.22 * h
    rb = 0.36 * h
    cx, cy = (x0 + x1) / 2, y1 - rb
    bowl = _ellipse_ring(cx, cy, w / 2, rb, stroke)
    rise = _arc(cx, cy, (w - stroke) / 2, h - rb - stroke / 2, 180, 55)
    return bowl.union(_stroked(rise, stroke, x0, y0, x1, y1)).intersection(box(x0, y0, x1, y1))


def digit_7(x0, y0, x1, y1):
    """7: a top bar and a diagonal down to the lower middle."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.24 * h
    diagonal = Polygon([(x1 - stroke * 1.1, y0 + stroke), (x1, y0 + stroke), (x0 + 0.42 * w + stroke * 1.05, y1),
                        (x0 + 0.42 * w - stroke * 0.05, y1)])
    return box(x0, y0, x1, y0 + stroke).union(diagonal.buffer(0)).union(
        Polygon([(x1 - stroke * 1.1, y0), (x1, y0), (x1, y0 + stroke), (x1 - stroke * 1.1, y0 + stroke)])
    ).intersection(box(x0, y0, x1, y1))


DIGITS = {1: digit_1, 2: digit_2, 3: digit_3, 4: digit_4, 5: digit_5, 6: digit_6, 7: digit_7}


def letter_t(x0, y0, x1, y1):
    """T (subscript): bar and stem."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.27 * h
    cx = (x0 + x1) / 2
    return box(x0, y0, x1, y0 + stroke).union(box(cx - stroke / 2, y0, cx + stroke / 2, y1))


def letter_c(x0, y0, x1, y1):
    """C: an open ring, the opening cut flat on the right (CINESTILL: a bold C; stock's Cc is thin and has a sub c)."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.18 * h
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    ring = _ellipse_ring(cx, cy, w / 2, h / 2, stroke)
    return ring.difference(box(cx + 0.05 * w, cy - 0.20 * h, x1 + 1, cy + 0.20 * h)).intersection(box(x0, y0, x1, y1))


def letter_d(x0, y0, x1, y1):
    """D (subscript): the stem and a half ring, stroked like letter_t."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.27 * h
    mid = x0 + 0.42 * w
    outer = box(x0, y0, mid, y1).union(affinity.scale(Point(mid, (y0 + y1) / 2).buffer(1, quad_segs=16), x1 - mid, h / 2))
    inner = box(x0 + stroke, y0 + stroke, mid, y1 - stroke).union(
        affinity.scale(Point(mid, (y0 + y1) / 2).buffer(1, quad_segs=16), max(x1 - mid - stroke, 0.3), max(h / 2 - stroke, 0.3)))
    return outer.difference(inner).intersection(box(x0, y0, x1, y1))


def letter_k(x0, y0, x1, y1):
    """K: the stock stem with an arm and a leg meeting at the stem's middle."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.24 * h
    s = x0 + stroke
    mid = y0 + 0.55 * h
    arm = Polygon([(s - 0.1, mid - 0.16 * h), (x1 - 0.30 * w, y0), (x1, y0), (s + 0.42 * w, y0 + 0.47 * h), (s - 0.1, mid + 0.14 * h)])
    leg = Polygon([(s + 0.12 * w, y0 + 0.40 * h), (s + 0.36 * w, y0 + 0.33 * h), (x1, y1), (x1 - 0.32 * w, y1)])
    return shapely.union_all([box(x0, y0, s, y1), arm.buffer(0), leg.buffer(0)]).intersection(box(x0, y0, x1, y1))


def letter_u(x0, y0, x1, y1):
    """U: two stems joined by a half ring at the foot, stroked like the stock capitals (KO ULTRAMAX)."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.24 * h
    ry = min(w / 2, 0.45 * h)
    cy = y1 - ry
    ring = _ellipse_ring((x0 + x1) / 2, cy, w / 2, ry, stroke).intersection(box(x0, cy, x1, y1))
    return shapely.union_all([box(x0, y0, x0 + stroke, cy), box(x1 - stroke, y0, x1, cy),
                              ring]).intersection(box(x0, y0, x1, y1))


def digit_1(x0, y0, x1, y1):
    """1: a stem with a flag at its top, stroked like digit_4 (KO 100)."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.26 * h
    stem_x = (x0 + x1) / 2 - stroke / 2 + 0.12 * w
    flag = LineString([(stem_x + stroke / 2, y0 + stroke / 2), (x0 + 0.10 * w, y0 + 0.42 * h)]).buffer(
        stroke / 2, cap_style='flat')
    return shapely.union_all([box(stem_x, y0, stem_x + stroke, y1), flag]).intersection(box(x0, y0, x1, y1))


def letter_n(x0, y0, x1, y1):
    """N: two stems and the diagonal, stroked like the stock capitals (X-E4 info tile of NOSTALGIC NEGATIVE)."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.24 * h
    diagonal = Polygon([(x0, y0), (x0 + stroke * 1.25, y0), (x1, y1), (x1 - stroke * 1.25, y1)])
    return shapely.union_all([box(x0, y0, x0 + stroke, y1), box(x1 - stroke, y0, x1, y1),
                              diagonal.buffer(0)]).intersection(box(x0, y0, x1, y1))


def letter_r(x0, y0, x1, y1):
    """R: the P with a leg from the bowl to the foot (X-E4 info tile of REALA ACE)."""
    w, h = x1 - x0, y1 - y0
    stroke = 0.24 * h
    leg = Polygon([(x0 + 0.35 * w, y0 + 0.52 * h), (x0 + 0.35 * w + stroke * 1.2, y0 + 0.52 * h), (x1, y1),
                   (x1 - stroke * 1.25, y1)])
    return letter_p(x0, y0, x1, y1).union(leg.buffer(0)).intersection(box(x0, y0, x1, y1))


def _fit(draw, bounds):
    return draw(*bounds)


# (slug, template, main letter, subscript letter); None keeps the stock one.
DESIGNS = [
    ('eterna', MONOCHROME, letter_e, None),
    ('bleach-bypass', MONOCHROME_R, letter_e, letter_b),
    ('neutral', MONOCHROME, identity, None),
    ('positive-film', MONOCHROME, letter_p, None),
    ('custom', MONOCHROME, star, None),
    ('new', MONOCHROME, plus, None),
    ('acros', MONOCHROME, letter_a, None),
    ('acros-ye', MONOCHROME_YE, letter_a, None),
    ('acros-r', MONOCHROME_R, letter_a, None),
    ('acros-g', MONOCHROME_G, letter_a, None),
    # LEICA X: an L with an X in the subscript notch (no Leica marks).
    ('leica-x', MONOCHROME_R, letter_l, letter_x),
    # The X100F card-film art (2026-11-13): PORTRA 400 K+P, SUPERIA 400 S+4, CINESTILL 800T C+T,
    # KODAK GOLD 200 K+G, on MONOCHROME + R like LEICA X.
    ('portra-400', MONOCHROME_R, letter_k, letter_p),
    ('superia-400', MONOCHROME_R, letter_s, digit_4),
    ('cinestill-800t', MONOCHROME_R, letter_c, letter_t),
    # CINESTILL 800T DAY: C with a D (the NIGHT film keeps C+T).
    # CINESTILL 800T DAY: C with a D. Only the FILM SIMULATION picker child list draws it (11-24); every other place and size shows the
    # NIGHT C+T icon, as the X70 does.
    ('cinestill-800t-day', MONOCHROME_R, letter_c, letter_d),
    ('kodak-gold-200', MONOCHROME_R, letter_k, letter_g),
    # The X100VI films' letters, for a body tile the X100VI has no artwork of (the X-E4's 60x30 info tile).
    ('nostalgic-neg', MONOCHROME_R, letter_n, letter_n),
    ('reala-ace', MONOCHROME_R, letter_r, letter_a),
    # KO's film sims (decomp/mods/ko-film-sims): each look's letter with a K in the notch, so none repeats another
    # film's icon (KODAK GOLD 200 is K+G, PORTRA 400 K+P, SUPERIA 400 S+4).
    ('ko-gold', MONOCHROME_R, letter_g, letter_k),
    ('ko-ultramax', MONOCHROME_R, letter_u, letter_k),
    ('ko-e100', MONOCHROME_R, letter_e, letter_k),
    ('ko-portra', MONOCHROME_R, letter_p, letter_k),
    ('ko-c200', MONOCHROME_R, letter_c, letter_k),
    ('ko-pro-400h', MONOCHROME_R, digit_4, letter_k),
    ('ko-100', MONOCHROME_R, digit_1, letter_k),
    ('ko-superia-x-tra', MONOCHROME_R, letter_s, letter_k),
]
# Provenance: the stock template each design is cut from.
TEMPLATES = {slug: [hex(key) for key in keys] for slug, keys, _, _ in DESIGNS}
# STOCK artwork restyled to M (monochrome family) and PN + small H/S (PRO Neg.):
# (stock slug, template picker/Q, main letter); the stock subscript stays.
PRO_NEG_HI = (0xff000428, 0xff00057f)
PRO_NEG_STD = (0xff000429, 0xff000580)
STOCK_REDRAWS = [
    ('monochrome', MONOCHROME, letter_m),
    ('mono-ye', MONOCHROME_YE, letter_m),
    ('mono-r', MONOCHROME_R, letter_m),
    ('mono-g', MONOCHROME_G, letter_m),
    ('pro-neg-hi', PRO_NEG_HI, letter_pn),
    ('pro-neg-std', PRO_NEG_STD, letter_pn),
]
ICON_ONLY_SLUGS = ['leica-x']


def generate(firmware, *, entries=None, templates=None, slugs=None, styles=('picker', 'q')):
    """{(slug, style): (width, height, GVFF bytes)} for every design (or the named slugs), one
    icon per style: the X70's picker and Q. Another body passes its own catalog (`entries`,
    gvff.catalog_from_layout), its `styles` (the X-T3 adds 'badge', the 150x42 menu row value)
    and `templates`: each X70 template pair of DESIGNS (MONOCHROME, ...) mapped to that body's
    own resource ids of the same film, one per style."""
    body = templates or {}
    for keys in [MONOCHROME, *(keys for slug, keys, _, _ in DESIGNS if slugs is None or slug in slugs)]:
        if len(body.get(keys, keys)) != len(styles):
            raise ValueError(f'template {[hex(k) for k in keys]}: no resource for each of {styles}')
    cut = {}
    def template(key):
        if key not in cut:
            cut[key] = Template(firmware, key, entries=entries)
        return cut[key]
    icons = {}
    for slug, keys, main, sub in DESIGNS:
        if slugs is not None and slug not in slugs:
            continue
        for index, (style, key) in enumerate(zip(styles, body.get(keys, keys))):
            stock = template(key)
            # Every main letter uses the stock B's box, whatever the template.
            letter_box = template(body.get(MONOCHROME, MONOCHROME)[index]).main
            # A style whose template has no subscript notch (the 150x42 badge) draws the main
            # letter only; LEICA X's badge is an L, its picker and Q icons L with an X.
            blob = stock.icon(_fit(main, letter_box), _fit(sub, stock.sub) if sub and stock.sub else None)
            icons[slug, style] = (stock.width, stock.height, blob)
    return icons



def generate_stock(firmware):
    """{(slug, 'picker' | 'q'): (width, height, GVFF bytes)} of the restyled stock icons."""
    icons = {}
    for slug, keys, main in STOCK_REDRAWS:
        for style, key in zip(('picker', 'q'), keys):
            stock = Template(firmware, key, strict=False)
            box_ = Template(firmware, MONOCHROME[style == 'q']).main if main is letter_m else stock.main
            if main is letter_m:   # a little wider than the stock B: M needs the room
                box_ = (box_[0], box_[1], box_[2] + 0.17 * (box_[2] - box_[0]), box_[3])
            icons[slug, style] = (stock.width, stock.height, stock.icon(main(*box_), None))
    return icons


if __name__ == '__main__':
    import argparse
    from tools.film_sim_recipes import DEFAULT_ELF, Firmware
    from tools.gvff import render
    parser = argparse.ArgumentParser(description='Render every generated film icon for review.')
    parser.add_argument('--preview', required=True, type=Path)
    parser.add_argument('--scale', type=int, default=8)
    args = parser.parse_args()
    args.preview.mkdir(parents=True, exist_ok=True)
    firmware = Firmware(DEFAULT_ELF)
    for (slug, style), (_, _, blob) in [*generate(firmware).items(), *((('stock-' + k[0], k[1]), v) for k, v in generate_stock(firmware).items())]:
        render(GVFF.parse(blob), args.preview / f'{slug}-{style}.png', scale=args.scale,
               background=(40, 40, 40, 255))
        print(slug, style, len(blob))
