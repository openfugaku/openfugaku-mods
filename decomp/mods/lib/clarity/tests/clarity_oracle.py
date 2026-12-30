"""Independent integer reference for lib/clarity (numpy, int64): the X100VI 1.31 CLARITY kernel.

Written from the specification in include/x70_clarity.h, not from the C control flow: cell means come from
reduceat sums, blurs from shifted-slice sums, the edge samples from fancy indexing, and the per-pixel
interpolation from closed-form indices and weights evaluated for every pixel pair at once.
"""
from functools import lru_cache

import numpy as np

MAX_COLUMNS, MAX_ROWS = 153, 102
# The levels' widths, sigma squared in pixels of the X100VI's 7728-pixel frame: the base near flat areas, the
# base near large edges, the level the edge test compares with, and the edge map.
FRAME_WIDTH = 7728
FLAT, EDGE, COARSE, MAP = 9271, 2053, 37693, 33525
THRESHOLD, KNEE, DETAIL_TENTHS, SHIFT = 100, 20, 9, 7
MAP_LOW, MAP_HIGH = 128, 255
SAMPLES = 4                                      # edge samples a cell

def shift_for(width, height):
    for shift in (2, 3, 4, 5):
        cell = 1 << shift
        if -(-width // cell) <= MAX_COLUMNS and -(-height // cell) <= MAX_ROWS:
            return shift
    raise ValueError('raster too large')


def weights(value):
    """recfClarityStill's table for s = 10 |value|, signed, by max(R, G, B)."""
    y = np.arange(256)
    s = 10 * abs(value)
    return np.sign(value) * np.select([y <= 10, y <= 112], [s * y // 10, s], s * (255 - y) // 143)


def correction(w, i):
    """trunc(w knee(0.9 i) / 128) for a weight w and i = Y - B codes."""
    x = DETAIL_TENTHS * np.asarray(i, np.int64)          # 1/10 code
    z = np.where(np.abs(x) <= 10 * KNEE, 2 * x, x + np.sign(x) * 10 * KNEE)   # 1/20 code
    p = np.asarray(w, np.int64) * z
    return np.sign(p) * (np.abs(p) // (20 << SHIFT))


def luma(packed):
    """packed: (height, pairs, 4) uint8 -> (height, width) int64 luma."""
    return packed[:, :, :2].reshape(packed.shape[0], -1).astype(np.int64)


def cell_means(y, shift):
    cell = 1 << shift
    height, width = y.shape
    sampled = y[0::4, (np.arange(width) % 4) < 2]       # every fourth row, every other pixel pair
    row_edges = np.arange(0, height, cell) // 4
    col_edges = np.arange(0, width, cell) // 2
    sums = np.add.reduceat(np.add.reduceat(sampled, row_edges, axis=0), col_edges, axis=1)
    counts = np.add.reduceat(np.add.reduceat(np.ones_like(sampled), row_edges, axis=0), col_edges, axis=1)
    return (sums * 256 + counts // 2) // counts


def box(plane, axis, r):
    padded = np.pad(plane, [(r, r) if a == axis else (0, 0) for a in (0, 1)], mode='edge')
    n = plane.shape[axis]
    total = sum(np.take(padded, np.arange(t, t + n), axis=axis) for t in range(2 * r + 1))
    return (total + r) // (2 * r + 1)


@lru_cache(None)
def blur_radii(variance, shift, zoom=4096):
    """Three box radii (cells, largest first, each 0..256 >> shift) for a level of sigma^2 `variance` pixels: the
    boxes add r (r + 1) / 3 cells squared each and the cell mean and interpolation 1/4, so the target sum of
    r (r + 1) is 3 variance (zoom / cell)^2 - 3/4. Of the triples within 1/32 of the target of the nearest, the
    most even, then the nearest."""
    R = 256 >> shift
    target = max(((3 * variance * zoom * zoom) >> (2 * shift)) - (3 << 22), 0)
    triples = [(a, b, c) for a in range(R, -1, -1) for b in range(a, -1, -1) for c in range(b, -1, -1)]
    error = lambda t: abs((sum(r * (r + 1) for r in t) << 24) - target)
    limit = min(map(error, triples)) + target // 32
    best = None
    for t in triples:
        e = error(t)
        if e <= limit and (best is None or (t[0] - t[2], e) < (best[0][0] - best[0][2], best[1])):
            best = (t, e)
    return best[0]


def blur(plane, variance, shift, zoom):
    for r in blur_radii(variance, shift, zoom):
        if r:
            plane = box(box(plane, 1, r), 0, r)
    return plane


def edge_map(y, coarse, shift):
    """M (Q8): 128 plus 127 times the share of a cell's four samples where |Y - E| > 100."""
    cell = 1 << shift
    height, width = y.shape
    rows, columns = coarse.shape
    def taps(n, count):
        start = np.arange(count) * cell
        extent = np.minimum(start + cell, n) - start
        return np.stack([start + extent // 4, start + 3 * extent // 4], 1)
    ry, rx = taps(height, rows), taps(width, columns)
    k = np.zeros_like(coarse)
    for a in (0, 1):
        for b in (0, 1):
            k += np.abs(256 * y[np.ix_(ry[:, a], rx[:, b])] - coarse) > 256 * THRESHOLD
    return 256 * MAP_LOW + (256 * (MAP_HIGH - MAP_LOW) // SAMPLES) * k


def frame_zoom(width, height):
    """The zoom (Q12) that scales the frame's levels to a raster: the width of the 3:2 picture it covers."""
    return (4096 * max(width, height * 3 // 2) + FRAME_WIDTH // 2) // FRAME_WIDTH


def base(y):
    """B (Q8) on the cell grid: the flat level, moving toward the edge level by the edge map (in codes)."""
    shift = shift_for(y.shape[1], y.shape[0])
    zoom = frame_zoom(y.shape[1], y.shape[0])
    s = cell_means(y, shift)
    m = (blur(edge_map(y, blur(s, COARSE, shift, zoom), shift), MAP, shift, zoom) + 128) >> 8
    flat, edge = blur(s, FLAT, shift, zoom), blur(s, EDGE, shift, zoom)
    return shift, flat + (((edge - flat) * (m - MAP_LOW) + 64) >> 7)


def chroma_term(cb, cr):
    """max(R, G, B) - Y at a chroma: BT.601 in Q8 at the centers of Cb and Cr's 4-code steps (half codes), rounded."""
    cb = 8 * (np.asarray(cb, np.int64) >> 2) + 3 - 256
    cr = 8 * (np.asarray(cr, np.int64) >> 2) + 3 - 256
    return (np.maximum(np.maximum(359 * cr, -183 * cr - 88 * cb), 454 * cb) + 256) >> 9


def tone_base(packed, shift):
    """The commonest chroma term of the shot's tone cells (the lowest such). Tone cells are one cell square, their
    columns half a cell left of the level's cells: column (k + cell / 4) // (cell / 2) for pair k, row y >> shift.
    A tone cell's chroma is the mean of 16 taps: rows y0 + (2 j + 1) cell / 8 and pairs p0 + (2 i + 1) cell / 16
    (i, j 0..3, clamped to the raster)."""
    height, pairs = packed.shape[:2]
    cell = 1 << shift
    q = cell >> 2
    rows, columns = -(-height // cell), (pairs - 1 + q) // (2 * q) + 1
    ys = np.minimum((np.arange(rows) * cell)[:, None] + (((2 * np.arange(4) + 1) * cell) >> 3), height - 1)
    ps = np.clip((np.arange(columns) * 2 * q - q)[:, None] + (((2 * np.arange(4) + 1) * 2 * q) >> 3), 0, pairs - 1)
    taps = packed[ys[:, None, :, None], ps[None, :, None, :]].astype(np.int64)     # rows, columns, 4, 4, 4
    cb, cr = ((taps[..., c].sum((2, 3)) + 8) >> 4 for c in (2, 3))
    return int(np.bincount(chroma_term(cb, cr).ravel(), minlength=256).argmax())


def tones(packed):
    """The max(R, G, B) each luma sample's weight is read at: Y plus the shot's commonest chroma term (the
    decoded law reads Y plus the pair's own chroma term)."""
    g = tone_base(packed, shift_for(packed.shape[1] * 2, packed.shape[0]))
    return tuple(np.minimum(packed[:, :, lane].astype(np.int64) + g, 255) for lane in (0, 1))


def apply(packed, value):
    """The clarity pass on a (height, pairs, 4) packed raster; returns (output, base B)."""
    y = luma(packed)
    height, width = y.shape
    shift, b = base(y)
    cell = 1 << shift
    rows, columns = b.shape
    span = 2 * cell
    # Rows: pixel row r centers at half-pixel 2r + 1; cell c centers at 2 cell c + cell.
    r = np.arange(height)
    u = 2 * r + 1 - cell
    s = u // span
    wy = u - s * span
    v = b[np.clip(s, 0, rows - 1)] * (span - wy)[:, None] + b[np.clip(s + 1, 0, rows - 1)] * wy[:, None]
    # Pairs: the pair of pixels 2k, 2k + 1 is centered on x = 2k + 1 (pixel edge coordinates).
    k = np.arange(width // 2)
    u = 2 * (2 * k + 1) - cell
    s = u // span
    wx = u - s * span
    acc = v[:, np.clip(s, 0, columns - 1)] * (span - wx) + v[:, np.clip(s + 1, 0, columns - 1)] * wx
    q = 2 * shift + 10                                  # B in codes
    level = (acc + (1 << (q - 1))) >> q
    w = weights(value)
    out = packed.copy()
    for lane, tone in enumerate(tones(packed)):
        yl = packed[:, :, lane].astype(np.int64)
        out[:, :, lane] = np.clip(yl + correction(w[tone], yl - level), 0, 255)
    return out, b
