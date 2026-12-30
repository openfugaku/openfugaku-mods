"""Film tables computed from the X100VI 1.31 update file: what its film chain does beyond a body's one-curve stage.
Nothing is fitted or smoothed and no photo is read.

The still stage develops a film's working-code recipe (lib/films' `still_working`: the X100VI's working codes, Adobe
RGB; lib/color-space converts to sRGB after every film stage), so every step here acts on working codes. After its
matrix the X100VI runs three channel curves, the chroma 2 x 2 at COLOR's level, the luma bands, an extended color bank
and a 17^3 RGB table. FILMS names what each film has of these beyond the body's stage. A film with its own channel
curves takes them as `curve_samples` (lib/film-derive computes its table at the still's COLOR level) with its bank's
parameters and its RGB table's words beside them. Any other film's bank and RGB table are one level-independent
table. REALA ACE's selective-color law is not in its table: the color-chrome pass runs it.
"""
from typing import NamedTuple

import numpy as np

SOURCE = 'x100vi-131'
GRID = 17
RGB_KNOTS = (*range(0, 256, 16), 255)     # a table's node positions on R, G and B
CURVE_SAMPLES = 257                       # lib/film-derive's FILM_DERIVE_SAMPLES


class Film(NamedTuple):
    curves: tuple[int, int, int] | None = None      # X100VI channel curve IDs R, G, B
    table: int | None = None                        # 17^3 RGB table index
    bank: int | None = None                         # extended color bank selector


# By lib/films/names.c ID: CLASSIC Neg., ETERNA BLEACH BYPASS, NOSTALGIC Neg., REALA ACE.
FILMS = {15: Film(curves=(19, 20, 21)), 16: Film(table=1, bank=7),
         17: Film(curves=(27, 28, 29), table=2, bank=8), 18: Film(table=3)}

# X100VI 1.31's 17^3 RGB tables: 18^3 u16 quads each, R fastest, nodes on a 12-bit scale.
TABLES, TABLE_BYTES = 0x1c893c0, 0xb640
TABLE_NODES = np.r_[np.arange(16) * 256.0, 4095.0]
# Its extended color bank presets: the luma and chroma knots, then a 2 x 2, a hue window and the two band groups.
BANK_KNOTS, BANK_WORDS = 0x3660e10, 0x365fea0
BANK_SIGNS = [0xfc00] * 4 + [0, 0, 0xff00] + [0xf800] * 14      # the sign bits of each word; 0 is unsigned


def signed(value, mask):
    return (value | mask) - 65536 if mask and value & mask else value


def color_bank(image, selector):
    """An extended color bank preset (selector from 1)."""
    codes = image.lookup(BANK_KNOTS, selector - 1, 6)['raw']
    v = [signed(x, m) for x, m in zip(image.lookup(BANK_WORDS, selector - 1, 21, 2)['raw'], BANK_SIGNS)]
    return dict(mode=codes[0], knots_a=codes[1:4], knots_b=codes[4:6], matrix=v[:4],
                window=dict(v4=v[4], v5=v[5], v6=v[6]), group_a=v[7:15], group_b=v[15:21])


# The bank's pixel law. Groups A and B are slope/intercept bands, f(k) = (gain_i + offset_i k / 256) / 256 with band i
# = the number of knots <= k; every factory preset is continuous at its knots. The gain is
# 1 + v6 / 256 w(hue) A(Y) B(|C|), chroma direction kept: A keys on output luma, B on chroma magnitude, and w is a
# cos^2 window on the 2 x 2's axis, v5 units wide below the axis and v4 above. The degrees per window unit are ours,
# measured on conversions of synthetic color patches by an X100VI.
WINDOW_DEG_PER_UNIT = 0.385


def axis_hue(matrix):
    """Hue (degrees of atan2(Cr, Cb)) of the stage's axis. The 2x2 is in
    (Cr, Cb) order, rows (c, -s), (s, c): its first output c*Cr - s*Cb is the
    component along (Cb, Cr) = (-s, c)."""
    c, _, s, _ = matrix
    return float(np.degrees(np.arctan2(c, -s)) % 360)


def bands(knots, offsets, gains, k):
    """A group's value at keys k: slope/intercept bands split at the knots."""
    i = np.searchsorted(knots, k, side='right')
    return (np.asarray(gains, float)[i] + np.asarray(offsets, float)[i] * k / 256) / 256


def window(preset):
    """(axis, half-width below, half-width above) in degrees of atan2(Cr, Cb)."""
    return (axis_hue(preset['matrix']), WINDOW_DEG_PER_UNIT * preset['window']['v5'],
            WINDOW_DEG_PER_UNIT * preset['window']['v4'])


def bank_stage(preset, y, cb, cr):
    """(Cb, Cr) after the bank; y is output luma (0-255), cb and cr centered."""
    axis, below, above = window(preset)
    d = (np.degrees(np.arctan2(cr, cb)) - axis + 180) % 360 - 180
    w = np.sin(np.pi / 2 * np.clip(1 - np.abs(d) / np.where(d < 0, below, above), 0, 1)) ** 2
    a = bands(preset['knots_a'], preset['group_a'][:4], preset['group_a'][4:], y)
    b = bands(preset['knots_b'], preset['group_b'][:3], preset['group_b'][3:], np.hypot(cb, cr))
    s = 1 + preset['window']['v6'] / 256 * w * a * b
    return cb * s, cr * s


def bank_fields(preset):
    """The bank as lib/film-derive's struct film_derive_bank: angles in 1/65536 turn of atan2(Cr, Cb), the band
    groups' knots, offsets and gains as stored."""
    axis, below, above = window(preset)
    turn = lambda degrees: int(round(degrees / 360 * 65536)) % 65536
    a, b = preset['group_a'], preset['group_b']
    if len(preset['knots_a']) != 3 or len(preset['knots_b']) != 2 or len(a) != 8 or len(b) != 6:
        raise ValueError('a bank has three luma knots and two chroma knots')
    return dict(axis=turn(axis), below=turn(below), above=turn(above), strength=int(preset['window']['v6']),
                luma_knots=[int(v) for v in preset['knots_a']], chroma_knots=[int(v) for v in preset['knots_b']],
                luma_offsets=[int(v) for v in a[:4]], luma_gains=[int(v) for v in a[4:]],
                chroma_offsets=[int(v) for v in b[:3]], chroma_gains=[int(v) for v in b[3:]])


def bank(preset):
    """The output YCbCr (n, 3) through an extended color bank."""
    def apply(ycc):
        cb, cr = bank_stage(preset, ycc[:, 0], ycc[:, 1] - 128, ycc[:, 2] - 128)
        return np.c_[ycc[:, 0], cb + 128, cr + 128]
    return apply


def rgb_table(image, index):
    """X100VI 17^3 table `index` as a function of 0..255 RGB, trilinear."""
    from scipy.interpolate import RegularGridInterpolator
    nodes = np.frombuffer(image.read(TABLES + index * TABLE_BYTES, TABLE_BYTES), '<u2').reshape(18, 18, 18, 4)
    table = RegularGridInterpolator((TABLE_NODES,) * 3, nodes[:17, :17, :17, :3].astype(float).transpose(2, 1, 0, 3))
    return lambda rgb: table(np.clip(rgb * 16, 0, 4095)) / 16


def to_ycc(rgb):
    """The film stage's BT.601 pair on an 8-bit scale, Q10 coefficients."""
    r, g, b = rgb.T
    y = (306 * r + 601 * g + 117 * b) / 1024
    return np.c_[y, 128 + (b - y) * 578 / 1024, 128 + (r - y) * 730 / 1024]


def to_rgb(ycc):
    y, cb, cr = ycc[:, 0], ycc[:, 1] - 128, ycc[:, 2] - 128
    return np.c_[y + cr * 1024 / 730, y - (306 * cr * 1024 / 730 + 117 * cb * 1024 / 578) / 601, y + cb * 1024 / 578]


def ycc_table(table):
    """The output YCbCr (n, 3) through an RGB table: the table's change at the color clipped to the RGB cube, added to
    the color itself, so a color outside the cube keeps what the cube cannot hold instead of being clipped."""
    def apply(x):
        rgb = np.clip(to_rgb(x), 0, 255)
        return x + to_ycc(table(rgb)) - to_ycc(rgb)
    return apply


def rgb_words(change):
    """lib/lut3d's LUT3D_RGB_NODE words of (n, 3) changes of (Y, Cb, Cr): luma to a quarter code, chroma to an
    eighth, each saturated to -128..127."""
    d = np.clip(np.asarray(change, float), -128, 127) + 128
    y, cb, cr = (np.rint(d[:, k] * s).astype(np.uint32) for k, s in ((0, 4), (1, 8), (2, 8)))
    return cb | y << 11 | cr << 21


def node_words(steps):
    """The table of `steps`, functions of YCbCr (n, 3), over the RGB cube, red fastest: each node's own color's
    change."""
    b, g, r = np.meshgrid(RGB_KNOTS, RGB_KNOTS, RGB_KNOTS, indexing='ij')
    rgb = np.stack([r.ravel(), g.ravel(), b.ravel()], -1).astype(float)
    ycc = np.c_[rgb @ [0.299, 0.587, 0.114], 128 + rgb @ [-0.168736, -0.331264, 0.5],
                128 + rgb @ [0.5, -0.418688, -0.081312]]
    out = ycc
    for step in steps:
        out = step(out)
    return rgb_words(out - ycc)


def channel_curves(image, body, ids):
    """The X100VI curves `ids` on the body's input, ending in working codes, each a function of one input in 0..1
    (lib/films' still_working curve is their mean's fit)."""
    from decomp.mods.lib.films import generate as films
    engine = films.recover(image)
    port = films.working(films.transfer(films.x100vi_curve(engine, 0),
                                        films.provia_curve(*films.stock_film_sources(body)),
                                        films.tone_curve(body), films.working_gray(engine)))
    return [lambda x, curve=engine['curves'][i]: port(curve, x) for i in ids]


def curve_samples(image, body, ids):
    """channel_curves as lib/film-derive takes them: (3, 257) u14 at matrix outputs 0, 1/256 ... 1."""
    return np.array([[min(16383, max(0, round(curve(k / (CURVE_SAMPLES - 1))))) for k in range(CURVE_SAMPLES)]
                     for curve in channel_curves(image, body, ids)], np.uint16)


def table(image, body, film):
    """(node words, order, curves) of a film of FILMS on `body`, as generate.tables returns them: its bank and RGB
    table in one table that applies after COLOR, or its channel curves, bank and RGB table's words (none: empty)."""
    curves, index, selector = FILMS[film]
    after = [] if index is None else [ycc_table(rgb_table(image, index))]
    preset = None if selector is None else color_bank(image, selector)
    if curves is None:
        return node_words([*([] if preset is None else [bank(preset)]), *after]), 'color-then-table', None
    return (node_words(after) if after else np.zeros(0, np.uint32), 'curves-then-table',
            (curve_samples(image, body, curves), None if preset is None else bank_fields(preset)))
