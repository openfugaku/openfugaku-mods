"""Film-simulation icon geometry for the FILM ICONS packs (film_icon_packs.py).

Two sets: "Monogram tiles" (FILM ICONS: TILES) and "Film-strip frame" (FILM
ICONS: FRAMES). film_icon_packs.py notes where a camera size needed a rework.

Geometry only: every icon is a list of (paint, shapely geometry) layers in
the camera's 36x36 picker cell (overlay units, top-left origin, y down; the
LCD stretches x by 9/8). Both sets use only 'ink': the theme's palette ink,
recoloured by the camera like stock artwork.

Nothing here is derived from Fujifilm artwork: the type is our own chamfered
monoline alphabet (GLYPHS below), and every shape is drawn from scratch.
`q_layers()` refits a picker icon into the 80x48 Q cell (ink rows 4..44).
"""
import math

import shapely
from shapely import affinity
from shapely.geometry import LineString, Point, Polygon, box

CELL = 36
Q_CELL = (80, 48)

# (slug, menu label, family). Order follows the camera's FILM SIMULATION list
# (the ACROS films keep the card dog-ear they had as card films), then the card films (LEICA X, a generic card film)
# and the film editor's NEW FILM.
FILMS = [
    ('provia', 'PROVIA / STANDARD', 'color'),
    ('velvia', 'Velvia / VIVID', 'color'),
    ('astia', 'ASTIA / SOFT', 'color'),
    ('classic-chrome', 'CLASSIC CHROME', 'color'),
    ('pro-neg-hi', 'PRO Neg. Hi', 'color'),
    ('pro-neg-std', 'PRO Neg. Std', 'color'),
    ('eterna', 'ETERNA', 'color'),
    ('bleach-bypass', 'ETERNA BLEACH', 'color'),
    ('classic-neg', 'Classic Negative', 'color'),
    ('nostalgic-neg', 'Nostalgic Neg.', 'color'),
    ('reala-ace', 'REALA ACE', 'color'),
    ('neutral', 'Neutral', 'color'),
    ('acros', 'ACROS', 'mono'),
    ('acros-ye', 'ACROS + Ye', 'mono'),
    ('acros-r', 'ACROS + R', 'mono'),
    ('acros-g', 'ACROS + G', 'mono'),
    ('mono', 'MONOCHROME', 'mono'),
    ('mono-ye', 'MONOCHROME + Ye', 'mono'),
    ('mono-r', 'MONOCHROME + R', 'mono'),
    ('mono-g', 'MONOCHROME + G', 'mono'),
    ('sepia', 'SEPIA', 'mono'),
    ('leica-x', 'LEICA X (card)', 'card'),
    ('custom', 'Card film (no icon=)', 'card'),
    ('new', 'NEW FILM (editor)', 'extra'),
]
SLUGS = [f[0] for f in FILMS]
LABEL = {f[0]: f[1] for f in FILMS}

# Our own packs' codes (STOCK keeps Fujifilm's artwork): up to three letters,
# M for the monochrome family. SUB is a small letter drawn beside the code,
# bottom-aligned (PRO Neg. H/S, filter Y/R/G).
CODES = {
    'provia': 'PRO', 'velvia': 'VEL', 'astia': 'AST', 'classic-chrome': 'CC',
    'pro-neg-hi': 'PN', 'pro-neg-std': 'PN', 'eterna': 'ETR', 'classic-neg': 'CN',
    'bleach-bypass': 'EB', 'nostalgic-neg': 'NN', 'reala-ace': 'RA', 'neutral': 'NEU',
    'mono': 'M', 'mono-ye': 'M', 'mono-r': 'M', 'mono-g': 'M', 'sepia': 'SEP',
    'acros': 'ACR', 'acros-ye': 'ACR', 'acros-r': 'ACR', 'acros-g': 'ACR', 'leica-x': 'LX',
}
SUB = {'pro-neg-hi': 'H', 'pro-neg-std': 'S', 'mono-ye': 'Y', 'mono-r': 'R', 'mono-g': 'G',
       'acros-ye': 'Y', 'acros-r': 'R', 'acros-g': 'G'}
# The dog-eared corner: card films, and ACROS, which keeps the artwork it had
# as built-in card films 208-211.
CARD = {'acros', 'acros-ye', 'acros-r', 'acros-g', 'leica-x', 'custom'}

# ---------------------------------------------------------------------------
# Our own type: a chamfered monoline alphabet on a 4x6 grid (y down). Curves
# are 45-degree chamfers, so the letters read as octagonal, not as the stock
# condensed bold capitals.
GLYPHS = {
    'A': [[(0, 6), (0, 1.5), (1.5, 0), (2.5, 0), (4, 1.5), (4, 6)], [(0, 3.6), (4, 3.6)]],
    'B': [[(0, 0), (0, 6), (3, 6), (4, 5), (4, 4), (3, 3), (0, 3)], [(0, 0), (3, 0), (4, 1), (4, 2), (3, 3)]],
    'C': [[(4, 0), (1, 0), (0, 1), (0, 5), (1, 6), (4, 6)]],
    'D': [[(0, 0), (0, 6), (2.8, 6), (4, 4.8), (4, 1.2), (2.8, 0), (0, 0)]],
    'E': [[(4, 0), (0, 0), (0, 6), (4, 6)], [(0, 3), (3, 3)]],
    'F': [[(0, 6), (0, 0), (4, 0)], [(0, 3), (3, 3)]],
    'G': [[(4, 0), (1, 0), (0, 1), (0, 5), (1, 6), (4, 6), (4, 3), (2, 3)]],
    'H': [[(0, 0), (0, 6)], [(4, 0), (4, 6)], [(0, 3), (4, 3)]],
    'I': [[(0, 0), (4, 0)], [(2, 0), (2, 6)], [(0, 6), (4, 6)]],
    'J': [[(4, 0), (4, 5), (3, 6), (1, 6), (0, 5)]],
    'K': [[(0, 0), (0, 6)], [(4, 0), (0, 3), (4, 6)]],
    'L': [[(0, 0), (0, 6), (4, 6)]],
    'M': [[(0, 6), (0, 0), (2, 3), (4, 0), (4, 6)]],
    'N': [[(0, 6), (0, 0), (4, 6), (4, 0)]],
    'O': [[(1, 0), (3, 0), (4, 1), (4, 5), (3, 6), (1, 6), (0, 5), (0, 1), (1, 0)]],
    'P': [[(0, 6), (0, 0), (3, 0), (4, 1), (4, 2.2), (3, 3.2), (0, 3.2)]],
    'Q': [[(1, 0), (3, 0), (4, 1), (4, 5), (3, 6), (1, 6), (0, 5), (0, 1), (1, 0)], [(2.7, 4.7), (4.5, 6.5)]],
    'R': [[(0, 6), (0, 0), (3, 0), (4, 1), (4, 2.2), (3, 3.2), (0, 3.2)], [(2.2, 3.2), (4, 6)]],
    'S': [[(4, 0.8), (3.2, 0), (1, 0), (0, 1), (0, 2), (1, 3), (3, 3), (4, 4), (4, 5), (3, 6), (0.8, 6), (0, 5.2)]],
    'U': [[(0, 0), (0, 5), (1, 6), (3, 6), (4, 5), (4, 0)]],
    'T': [[(0, 0), (4, 0)], [(2, 0), (2, 6)]],
    'V': [[(0, 0), (0, 2.5), (2, 6), (4, 2.5), (4, 0)]],
    'W': [[(0, 0), (0.5, 6), (2, 3.8), (3.5, 6), (4, 0)]],
    'X': [[(0, 0), (4, 6)], [(4, 0), (0, 6)]],
    'Y': [[(0, 0), (2, 3), (4, 0)], [(2, 3), (2, 6)]],
    'Z': [[(0, 0), (4, 0), (0, 6), (4, 6)]],
    '+': [[(0, 3), (4, 3)], [(2, 1), (2, 5)]],
}


def text(code, cx, cy, height, stroke, width=None, gap=None):
    """Code centred on (cx, cy); letters `height` tall (stroke outer edge)."""
    inner_h = height - stroke
    sy = inner_h / 6
    sx = (width - stroke) / 4 if width else sy
    gap = stroke * 0.9 if gap is None else gap
    advance = 4 * sx + stroke + gap
    total = advance * len(code) - gap
    x = cx - total / 2 + stroke / 2
    top = cy - inner_h / 2
    parts = []
    for ch in code:
        for line in GLYPHS[ch]:
            pts = [(x + px * sx, top + py * sy) for px, py in line]
            parts.append(LineString(pts).buffer(stroke / 2, cap_style='square', join_style='mitre', mitre_limit=2.2))
        x += advance
    return shapely.union_all(parts).intersection(box(0, 0, 999, 999))


def text_width(code, height, stroke, width=None, gap=None):
    sy = (height - stroke) / 6
    sx = (width - stroke) / 4 if width else sy
    gap = stroke * 0.9 if gap is None else gap
    return (4 * sx + stroke + gap) * len(code) - gap


# (height, stroke, letter width, sub height, sub stroke, sub width) by code
# length, for tiles ('a') and frames ('e'); without a sub the sub is ignored.
FIT = {
    'a': {1: (15, 2.6, 10, 10, 1.8, 6.5), 2: (14, 2.2, 8, 10, 1.7, 6.2), 3: (13, 1.8, 5.5, 9, 1.5, 5.4)},
    'e': {1: (12, 2.3, 9, 8, 1.7, 5.8), 2: (12, 2.0, 7.5, 8, 1.7, 5.8), 3: (12, 1.7, 5.2, 7.6, 1.5, 5.0)},
}
FIT_PLAIN = {'a': {1: (15, 2.6, 10), 2: (15, 2.6, 10), 3: (13, 2.2, 7)},
             'e': {1: (12, 2.3, 9), 2: (12, 2.3, 9), 3: (12, 2.0, 6.5)}}


def code_mark(slug, key):
    """The film's code centred in the cell, with its small suffix letter."""
    code, sub = CODES[slug], SUB.get(slug)
    n = len(code)
    if not sub:
        h, st, w = FIT_PLAIN[key][n]
        return text(code, 18, 18, h, st, width=w)
    h, st, w, sh, sst, sw = FIT[key][n]
    main_w = text_width(code, h, st, width=w)
    gap = 1.6
    left = 18 - (main_w + gap + sw) / 2
    main = text(code, left + main_w / 2, 18, h, st, width=w)
    small = text(sub, left + main_w + gap + sw / 2, 18 + h / 2 - sh / 2, sh, sst, width=sw)
    return main.union(small)


# ---------------------------------------------------------------------------
# Shape helpers.

def rrect(x0, y0, x1, y1, r):
    return box(x0 + r, y0 + r, x1 - r, y1 - r).buffer(r, quad_segs=8)


def ring(geom, width):
    return geom.difference(geom.buffer(-width))


def outline(x0, y0, x1, y1, r, width):
    return ring(rrect(x0, y0, x1, y1, r), width)


def circle(cx, cy, r):
    return Point(cx, cy).buffer(r, quad_segs=16)


def line(points, width, cap='round'):
    return LineString(points).buffer(width / 2, cap_style=cap, join_style='round')


def star(cx, cy, outer, inner=None, points=5):
    inner = inner or outer * 0.45
    pts = []
    for k in range(points * 2):
        r = outer if k % 2 == 0 else inner
        a = -math.pi / 2 + k * math.pi / points
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return Polygon(pts)


def plus(cx, cy, arm, bar):
    return box(cx - arm, cy - bar / 2, cx + arm, cy + bar / 2).union(box(cx - bar / 2, cy - arm, cx + bar / 2, cy + arm))


def dog_ear(geom, x1, y0, size):
    """Cut the top-right corner diagonally (the 'card film' mark)."""
    cut = Polygon([(x1 - size, y0 - 1), (x1 + 1, y0 - 1), (x1 + 1, y0 + size)])
    return geom.difference(cut)


def hatch(region, spacing=3.2, width=1.4, angle=45):
    lines = []
    for k in range(-40, 40):
        o = k * spacing
        lines.append(LineString([(o - 60, 60), (o + 60, -60)]).buffer(width / 2, cap_style='flat'))
    return shapely.union_all(lines).intersection(region)


# ---------------------------------------------------------------------------
# Set A: monogram tiles. Outline rounded square, our chamfered two-letter code;
# the B&W family is an inverted (filled) tile; a filter shows as a bottom bar
# with its letter; card films have a dog-eared corner.

def set_a(slug):
    x0, y0, x1, y1 = 1.5, 3, 34.5, 33
    tile = rrect(x0, y0, x1, y1, 4)
    card = slug in CARD
    if card:
        tile = dog_ear(tile, x1, y0, 8)
    filled = (slug in ('mono', 'mono-ye', 'mono-r', 'mono-g', 'sepia') or slug.startswith('acros'))
    if slug == 'custom':
        mark = star(18, 18, 9.5)
    elif slug == 'new':
        mark = plus(18, 18, 8.5, 3.2)
    else:
        mark = code_mark(slug, 'a')
    if filled:
        body = tile.difference(mark)
        layers = [('ink', body)]
    else:
        frame = ring(tile, 2.2)
        ink = frame.union(mark)
        layers = [('ink', ink)]
    if card:
        layers.append(('ink', Polygon([(x1 - 8, y0), (x1 - 8, y0 + 6.5), (x1 - 1.5, y0 + 6.5)]).buffer(0)))
    return layers


# ---------------------------------------------------------------------------
# Set E: film-strip frame. An outline frame with sprocket ticks above and
# below, the code in the window. B&W films invert the window (a negative).

def set_e(slug):
    x0, y0, x1, y1 = 1.5, 3.5, 34.5, 32.5
    outer = ring(box(x0, y0, x1, y1), 1.6)
    win = box(x0 + 1.6, 9.5, x1 - 1.6, 26.5)
    rails = box(x0, 8.2, x1, 9.6).union(box(x0, 26.4, x1, 27.8))
    ticks = shapely.union_all([box(x0 + 3.2 + 6 * k, 4.9, x0 + 5.8 + 6 * k, 6.9) for k in range(5)] +
                              [box(x0 + 3.2 + 6 * k, 29.1, x0 + 5.8 + 6 * k, 31.1) for k in range(5)])
    frame = outer.union(rails).union(ticks)
    neg = slug in ('mono', 'mono-ye', 'mono-r', 'mono-g', 'sepia') or slug.startswith('acros')
    if slug == 'custom':
        mark = star(18, 18, 7.5)
    elif slug == 'new':
        mark = plus(18, 18, 6.5, 2.8)
    else:
        mark = code_mark(slug, 'e')
    g = frame.union(win.difference(mark) if neg else mark)
    if slug in CARD:
        g = g.difference(Polygon([(x1 - 7, y0 - 1), (x1 + 1, y0 - 1), (x1 + 1, y0 + 7)]))
        g = g.union(Polygon([(x1 - 7, y0), (x1 - 7, y0 + 6), (x1 - 1, y0 + 6)]))
    return [('ink', g)]


SETS = {
    'a': ('Monogram tiles', set_a),
    'e': ('Film-strip frame', set_e),
}


def layers(set_key, slug):
    out = []
    for paint, geom in SETS[set_key][1](slug):
        geom = geom.intersection(box(0, 0, CELL, CELL))
        if not geom.is_empty:
            out.append((paint, geom))
    return out


def q_layers(set_key, slug):
    """The picker artwork refitted to the Q cell: ink rows 4..44, centred."""
    src = layers(set_key, slug)
    x0, y0, x1, y1 = shapely.union_all([g for _, g in src]).bounds
    s = 40 / (y1 - y0)
    w = (x1 - x0) * s
    dx = (Q_CELL[0] - w) / 2 - x0 * s
    dy = 4 - y0 * s
    return [(p, affinity.affine_transform(g, [s, 0, 0, s, dx, dy])) for p, g in src]
