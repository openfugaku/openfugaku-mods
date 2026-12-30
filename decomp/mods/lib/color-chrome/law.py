"""COLOR CHROME EFFECT / FX BLUE: the pixel law of lib/color-chrome.

One module for three users:

- `generate.py` turns the firmware's tables and law.json into the C
  constants;
- the integer model (`config`, `tables`, `apply`) is what the compiled
  library must equal bit for bit (tests/qualify.py);
- the float model (`float_delta`) is what law.json's values were fitted with
  against X100VI pairs. It differs from the integer model only by rounding.

There are two laws. On X100VI working codes (lib/films layout W: the films
this library's working banks serve) it is the X100VI 1.31 firmware's numbers
alone, with nothing fitted:

  u, v   = Cb - 128, Cr - 128 of a packed Y0 Y1 Cb Cr pair
  A      = max(0, -(a v + b u) over the header's six pairs (a, b)) / 1024
  p      = atan2(u, v), degrees (the angle runs from +Cr to +Cb)
  row i  acts at node boundaries[i]; between nodes the two rows mix linearly
           in p, node 5 to node 0 through 360
  x      = max(0, Y - A), the row-function input
  Y'     = max(0, Y - A * G(x)), G the mixed row functions, Q8

The reading of the numbers is inferred: it is the one that reproduces the
X100VI's own pictures. No trace of the hardware shows it.

A stock film's still holds sRGB codes, where the node law does not apply. It
keeps the fitted sector law:

  u, v   = Cb - 128, Cr - 128 of a packed Y0 Y1 Cb Cr pair
  h      = atan2(v, u), raw BT.601 hue; sector s = [b_s, b_s+1) of the
           decoded boundaries b = 47, 83, 156, 194, 286, 347, no offset or blend
  row    = the profile row of sector s (assumed.row_sectors)
  A_f    = sum over the family's header triples of max(0, n . (u, v)): chroma
           half-planes whose normals n are the decoded header triples
           (assumed.planes: which triples, their order and sign)
  D      = kappa_f * A_f * scale_row / 256, family f and scale (Q8 of the
           family's Weak shape) of the row (8 bits, even for FX Blue, whose
           G is flat at 128; saturating at 255, which only chroma outside
           the RGB cube reaches)
  M      = Y - min(R, G, B) = -min(1.402 v, -0.344136 u - 0.714136 v, 1.772 u),
           a function of (u, v) only
  x      = max(0, Y - M) = min(R, G, B), the row-function input
  G_f(x) = the family's decoded Weak row function (0..128)
  Y'     = max(0, Y - D * G_f(x) / 256)

A row is one family: in the combined profiles the FX Blue rows replace the
Color Chrome rows. STRONG is exactly twice WEAK in every decoded row.

law.json holds only the fitted parameters (`assumed`); the decoded tables
are read from the X100VI update by firmware_tables.py. law.json's optional `assumed.families` lists
per-film-family kappa, each with the films it applies to by their MakerNote
names. They are written by the fit only when the law depends on the film.
Other films use the default law.

Each of the six rows of every decoded profile is a scaled copy of one of two
Weak shapes (Color Chrome or FX Blue). The profile therefore reduces to
(family, scale) per row, checked exactly in `derive`.
"""
from dataclasses import dataclass
import json
import math
from pathlib import Path

import numpy as np

LAW = Path(__file__).with_name('law.json')
CHROME, BLUE = 0, 1
FAMILIES = ('chrome', 'blue')
BANKS = ('ordinary', 'reala_ace')
# Law banks, in the C library's order (X70_CHROME_*), and the decoded bank each reads. A bank on X100VI working
# codes (lib/films layout W, where the X100VI runs its selective color) is the same decoded bank under the node law.
LAW_BANKS = {'ordinary': 'ordinary', 'reala_ace': 'reala_ace', 'reala_ace_working': 'reala_ace',
             'ordinary_working': 'ordinary'}


WORKING_BANKS = ('reala_ace_working', 'ordinary_working')


def law_bank(reala, working=False):
    return ('reala_ace' if reala else 'ordinary') + ('_working' if working else '')


# Weak shapes: ordinary profile "10" row 0 (Color Chrome Weak) and "01" row 1
# (FX Blue Weak, full row).
SHAPE_SOURCE = {CHROME: ('10', 0), BLUE: ('01', 1)}
DEG = 64                                    # hue unit: 1/64 degree
TURN = 360 * DEG
ATAN_STEPS = 64
ATAN = [round(math.degrees(math.atan(i / ATAN_STEPS)) * DEG) for i in range(ATAN_STEPS + 1)]
# BT.601 full-range Y - min(R, G, B) coefficients, Q12: R - Y = 1.402 v,
# G - Y = -0.344136 u - 0.714136 v, B - Y = 1.772 u.
MIN_R, MIN_GU, MIN_GV, MIN_B = 5743, 1410, 2925, 7258
KAPPA_Q = 24
MAP_ENTRIES = 128 * 128
# Captured film values (lib/films' film_still_selected) of the color films
# by MakerNote name: stock X70 values, then FIRST + the X100VI films' enum
# order (lib/films/generate.py STOCK_SLUGS, X100VI_SLUGS, enum).
FILM_VALUE = {'PROVIA': 0, 'ASTIA': 1, 'VELVIA': 3, 'PRO Neg. Std': 11, 'PRO Neg. Hi': 12, 'CLASSIC CHROME': 13,
              'ETERNA': 14, 'CLASSIC Neg.': 15, 'ETERNA BLEACH BYPASS': 16, 'NOSTALGIC Neg.': 17, 'REALA ACE': 18}
FAMILY_KEYS = ('kappa',)
PLANE_SHIFT = 10                 # the node law's header planes: luma codes per 1024
NODE_Q = 12                      # its mixing weight between nodes


def load(path=LAW):
    """law.json's fitted parameters with the decoded firmware tables as `decoded`."""
    from decomp.mods.lib.color_chrome.firmware_tables import firmware_tables
    return dict(json.loads(Path(path).read_text()), decoded=firmware_tables())


def save(law, path=LAW):
    """law.json (without the decoded tables)."""
    Path(path).write_text(json.dumps({k: v for k, v in law.items() if k != 'decoded'}, indent=1) + '\n')


def shape(row):
    return tuple(row[:3]), tuple(row[3:7]), tuple(row[7:11])


def _round_away(x):
    return int(math.floor(abs(x) + 0.5)) * (1 if x >= 0 else -1)


def derive(law):
    """Families, and (family, scale Q8 of Weak) for every row of every
    profile, checking that each row is round(scale x Weak shape)."""
    decoded = law['decoded']
    shapes = {}
    for family, (key, row) in SHAPE_SOURCE.items():
        shapes[family] = shape(decoded['ordinary'][key]['rows'][row])
    profiles = {}
    for bank in BANKS:
        for key, profile in decoded[bank].items():
            out = []
            for row in profile['rows']:
                codes, primary, secondary = shape(row)
                if not any(primary) and not any(secondary):
                    out.append((CHROME, 0))
                    continue
                matches = []
                for family, (fc, fp, fs) in shapes.items():
                    if codes != fc:
                        continue
                    scale = secondary[0] * 256 / fs[0]
                    if scale == int(scale) and all(_round_away(scale / 256 * w) == g
                                                   for w, g in zip(fp + fs, primary + secondary)):
                        matches.append((family, int(scale)))
                if len(matches) != 1:
                    raise ValueError(f'{bank} {key}: row {row} is not a scaled Weak shape')
                out.append(matches[0])
            profiles[bank, key] = out
    return shapes, profiles


def bounds(law):
    return tuple(b * DEG for b in law['decoded']['boundaries'])


def by_sector(law, rows):
    """Per-row values in sector order: sector row_sectors[r] takes row r."""
    order = law['assumed']['row_sectors']
    if sorted(order) != list(range(6)):
        raise ValueError(f'row_sectors {order} is not a permutation of the six sectors')
    out = [None] * 6
    for r, s in enumerate(order):
        out[s] = rows[r]
    return out


def planes(law, bank, effect, blue):
    """Per family two (Cb, Cr) half-plane normals from the profile's header triples."""
    profile = law['decoded'][LAW_BANKS[bank]].get(f'{effect}{blue}')
    header = profile['header'] if profile else [0] * 12
    out = []
    for family in FAMILIES:
        p = law['assumed']['planes'][family]
        normals = []
        for t in p['triples']:
            a, b = header[3 * t], header[3 * t + 1]
            n = (a, b) if p['order'] == 'cb_cr' else (b, a)
            normals.append(tuple(p['sign'] * x for x in n))
        out.append((normals + [(0, 0)] * 2)[:2])
    return out


def node_planes(law, bank, effect, blue):
    """The header's six pairs as (Cb, Cr) normals whose largest positive product is 1024 A."""
    profile = law['decoded'][LAW_BANKS[bank]].get(f'{effect}{blue}')
    header = profile['header'] if profile else [0] * 12
    return tuple((-header[2 * i + 1], -header[2 * i]) for i in range(6))


def kappa_ints(assumed):
    return tuple(round(assumed['kappa'][f] * (1 << KAPPA_Q)) for f in FAMILIES)


@dataclass
class Config:
    """The integer configuration lib/color-chrome prepares tables from
    (struct x70_chrome_config, word for word)."""
    bounds: tuple           # six sector starts or nodes, 1/64 degree, ascending
    family: tuple           # per sector or node
    scale: tuple            # per sector or node, Q8 of Weak
    kappa: tuple            # per family, Q24 drop per plane unit (the node law: 0)
    planes: tuple           # six (Cb, Cr) normals: the node law's, or two per family and two unused
    nodes: int              # 1: the node law
    codes: tuple            # per family, 3
    primary: tuple          # per family, 4
    secondary: tuple        # per family, 4

    def words(self):
        """The C struct's 57 little-endian words."""
        w = [*self.bounds, *self.family, *self.scale, *self.kappa]
        w += [x for n in self.planes for x in n] + [self.nodes]
        for f in (CHROME, BLUE):
            w += [*self.codes[f], 0, *self.primary[f], *self.secondary[f]]
        return [x & 0xffffffff for x in w]


def families(law):
    """The checked family overrides: [(films, assumed with the override)]."""
    out, seen = [], set()
    for family in law['assumed'].get('families', []):
        films = family['films']
        if not films or set(films) - FILM_VALUE.keys() or seen & set(films) or set(family) - {'films', *FAMILY_KEYS}:
            raise ValueError(f'family {family}: films must be known and in one family, keys {FAMILY_KEYS}')
        seen |= set(films)
        out.append((films, dict(law['assumed'], **{k: v for k, v in family.items() if k != 'films'})))
    return out


def assumed_for(law, film=None):
    """The assumed parameters for a film (MakerNote name): its family's, else the default."""
    return next((a for films, a in families(law) if film in films), law['assumed'])


def config(law, effect, blue, reala=False, film=None, working=False):
    """Config for Color Chrome level `effect` and FX Blue level `blue`
    (0 OFF, 1 WEAK, 2 STRONG) of `film`'s law, or None when nothing applies.
    `working`: the node law, on working codes."""
    if not reala and not effect and not blue:
        return None
    shapes, profiles = derive(law)
    bank = law_bank(reala, working)
    rows = profiles[LAW_BANKS[bank], f'{effect}{blue}']
    if working:
        kappa, normals = (0, 0), node_planes(law, bank, effect, blue)
    else:
        rows = by_sector(law, rows)
        kappa = kappa_ints(assumed_for(law, film))
        normals = tuple(n for fam in planes(law, bank, effect, blue) for n in fam) + ((0, 0),) * 2
    return Config(bounds=bounds(law), family=tuple(f for f, _ in rows), scale=tuple(s for _, s in rows),
                  kappa=kappa, planes=normals, nodes=int(working),
                  codes=tuple(shapes[f][0] for f in (CHROME, BLUE)),
                  primary=tuple(shapes[f][1] for f in (CHROME, BLUE)),
                  secondary=tuple(shapes[f][2] for f in (CHROME, BLUE)))


# ---- Integer model ---------------------------------------------------------

def hue(u, v):
    """Integer atan2(v, u), 1/64 degree in [0, TURN). Octant reduction, then
    a 65-entry table of atan(i/64) with linear interpolation in Q12."""
    u = np.asarray(u, np.int64); v = np.asarray(v, np.int64)
    ax, ay = np.abs(u), np.abs(v)
    lo, hi = np.minimum(ax, ay), np.maximum(ax, ay)
    t = np.where(hi > 0, (lo << 12) // np.maximum(hi, 1), 0)
    i, f = t >> 6, t & 63
    table = np.array(ATAN + [ATAN[-1]], np.int64)
    a = table[i] + (((table[i + 1] - table[i]) * f) >> 6)
    a = np.where(ax >= ay, a, 90 * DEG - a)
    a = np.where(u >= 0, np.where(v >= 0, a, TURN - a), np.where(v >= 0, 180 * DEG - a, 180 * DEG + a))
    return np.where((ax | ay) == 0, 0, a % TURN)


def gate(codes, primary, secondary):
    """Row function at x = 0..255, clamped to 0..255."""
    x = np.arange(256, dtype=np.int64)
    i = (x[:, None] >= np.asarray(codes)[None]).sum(axis=1)
    p, s = np.asarray(primary, np.int64)[i], np.asarray(secondary, np.int64)[i]
    return np.clip(s + ((p * x) >> 8), 0, 255)


def sector(b, h):
    """Sector index of hue h (array) for ascending sector starts b."""
    out = np.zeros(np.shape(h), np.int64)
    for s in range(6):
        out = np.where((h - b[s]) % TURN < (b[(s + 1) % 6] - b[s]) % TURN, s, out)
    return out


def halved(c, f):
    """1 when family f's row function is flat at 128 over at least half its input and so halves D there: D is
    rounded to an even value, so that drop is the law's rounded once (an odd D rounds again, ties up)."""
    return int(c.primary[f][0] == 0 and c.secondary[f][0] == 128 and c.codes[f][0] >= 128)


def node_tables(c, u2, v2):
    """(D of Color Chrome, D of FX Blue, A) of the node law at the bins' centers."""
    a2 = np.zeros(u2.shape, np.int64)
    for nu, nv in c.planes:
        a2 = np.maximum(a2, nu * u2 + nv * v2)
    a2[64, 64] = 0                                  # a gray pair's bin: A is 0 at (128, 128), not at its center
    h = hue(v2, u2)
    s = sector(c.bounds, h)
    following = (s + 1) % 6
    start, end = np.array(c.bounds)[s], np.array(c.bounds)[following]
    w = (((h - start) % TURN) << NODE_Q) // ((end - start) % TURN)
    drops = []
    for f in (CHROME, BLUE):
        scale = np.where(np.array(c.family) == f, c.scale, 0)
        mixed = scale[s] * ((1 << NODE_Q) - w) + scale[following] * w
        even, shift = halved(c, f), 1 + PLANE_SHIFT + NODE_Q + 8
        d = ((a2 * mixed + (1 << (shift + even - 1))) >> (shift + even)) << even
        drops.append(np.minimum(d, 255 >> even << even))
    return drops[0], drops[1], np.minimum((a2 + (1 << PLANE_SHIFT)) >> (PLANE_SHIFT + 1), 255)


def tables(c):
    """(map, shares, gates), as x70_chrome_prepare builds them, indexed by
    (cr >> 1) << 7 | (cb >> 1) (128 x 128, each entry evaluated at the
    center of its 2 x 2 bin, in half units u2 = 2 u, v2 = 2 v):
    map = D_chrome | D_blue << 8 (u16, 0 when both are 0, so the row skips
    the pair), shares = what Y loses before the row function reads it (u8:
    M, or the node law's A), and gates[family][x] (u8)."""
    cr, cb = np.meshgrid(np.arange(0, 256, 2), np.arange(0, 256, 2), indexing='ij')
    u2, v2 = 2 * cb + 1 - 256, 2 * cr + 1 - 256
    gates = np.stack([gate(c.codes[f], c.primary[f], c.secondary[f]) for f in (CHROME, BLUE)]).astype(np.uint8)
    if c.nodes:
        chrome, blue, share = node_tables(c, u2, v2)
        table = (chrome | blue << 8).astype(np.uint16).reshape(MAP_ENTRIES)
        return table, np.where(table > 0, share.reshape(MAP_ENTRIES), 0).astype(np.uint8), gates
    s = sector(c.bounds, hue(u2, v2))
    fam, sc = np.array(c.family)[s], np.array(c.scale)[s]
    a2 = np.zeros(s.shape, np.int64)
    for f in (CHROME, BLUE):
        for nu, nv in c.planes[2 * f:2 * f + 2]:
            a2 += np.where(fam == f, np.maximum(nu * u2 + nv * v2, 0), 0)
    kappa = np.array(c.kappa, np.int64)[fam]
    even = np.array([halved(c, f) for f in (CHROME, BLUE)], np.int64)[fam]
    d = ((a2 * sc * kappa + (1 << (32 + even))) >> (33 + even)) << even
    d = np.minimum(d, 255 >> even << even)                    # beyond 8 bits the drop saturates
    m = np.minimum(np.minimum(MIN_R * v2, -MIN_GU * u2 - MIN_GV * v2), MIN_B * u2)
    m = np.minimum((-m + 4096) >> 13, 255)
    active = d > 0                                            # 0: the row skips the pair
    table = np.where(active, d << (8 * fam), 0).astype(np.uint16).reshape(MAP_ENTRIES)
    shares = np.where(active, m, 0).astype(np.uint8).reshape(MAP_ENTRIES)
    return table, shares, gates


def map_index(cb, cr):
    return (np.asarray(cr) >> 1) << 7 | (np.asarray(cb) >> 1)


def apply(packed, table, shares, gates):
    """Packed (rows, pairs, 4) Y0 Y1 Cb Cr uint8 -> the pass's output."""
    p = packed.astype(np.int64)
    index = map_index(p[..., 2], p[..., 3])
    e = table[index].astype(np.int64)
    dc, db, m = e & 0xff, e >> 8, shares[index].astype(np.int64)
    out = packed.copy()
    for k in (0, 1):
        y = p[..., k]
        x = np.maximum(y - m, 0)
        d = (dc * gates[CHROME][x] + db * gates[BLUE][x] + 128) >> 8
        out[..., k] = np.where(y > d, y - d, 0).astype(np.uint8)
    return out


# ---- Float model (fitting) -------------------------------------------------

def node_delta(law, effect, blue, y, cb, cr, reala=False):
    """Luma drop (float, levels) of the node law for full-resolution working-code Y, Cb, Cr."""
    if not reala and not effect and not blue:
        return np.zeros(np.shape(y))
    shapes, profiles = derive(law)
    bank = law_bank(reala, True)
    rows = profiles[LAW_BANKS[bank], f'{effect}{blue}']
    y, u, v = np.asarray(y, float), np.asarray(cb, float) - 128, np.asarray(cr, float) - 128
    a = np.maximum(0, np.max([nu * u + nv * v for nu, nv in node_planes(law, bank, effect, blue)], 0)) / (1 << PLANE_SHIFT)
    x = np.maximum(y - a, 0)
    functions = []
    for family, scale in rows:
        codes, primary, secondary = shapes[family]
        i = (x[..., None] >= np.asarray(codes)).sum(-1)
        functions.append(np.maximum(np.asarray(secondary, float)[i] + np.asarray(primary, float)[i] * x / 256, 0) * scale / 65536)
    p, nodes = np.degrees(np.arctan2(u, v)) % 360, np.array(law['decoded']['boundaries'], float)
    i = (np.searchsorted(nodes, p, 'right') - 1) % 6
    j = (i + 1) % 6
    w = ((p - nodes[i]) % 360) / ((nodes[j] - nodes[i]) % 360)
    g = np.choose(i, functions) * (1 - w) + np.choose(j, functions) * w
    return np.minimum(a * g, np.maximum(y, 0))


def float_delta(law, effect, blue, y, cb, cr, reala=False, assumed=None):
    """Luma drop (float, levels) the law predicts for full-resolution Y, Cb, Cr
    (sRGB codes, 8-bit units, Cb/Cr centered on 128; node_delta takes working codes). `assumed` overrides
    law['assumed'] (the fitter's trial parameters)."""
    a = dict(law['assumed'], **(assumed or {}))
    if not reala and not effect and not blue:
        return np.zeros(np.shape(y))
    trial = dict(law, assumed=a)
    shapes, profiles = derive(trial)
    bank = law_bank(reala)
    rows = by_sector(trial, profiles[LAW_BANKS[bank], f'{effect}{blue}'])
    normals = planes(trial, bank, effect, blue)
    u, v = np.asarray(cb, float) - 128, np.asarray(cr, float) - 128
    h = np.degrees(np.arctan2(v, u)) % 360
    b = law['decoded']['boundaries']
    s = np.zeros(h.shape, int)
    for k in range(6):
        s = np.where((h - b[k]) % 360 < (b[(k + 1) % 6] - b[k]) % 360, k, s)
    fam = np.array([f for f, _ in rows])[s]
    sc = np.array([x for _, x in rows], float)[s]
    amount = np.zeros(h.shape)
    for f in (CHROME, BLUE):
        for nu, nv in normals[f]:
            amount += np.where(fam == f, np.maximum(nu * u + nv * v, 0), 0)
    kappa = np.array([trial['assumed']['kappa'][f] for f in FAMILIES])[fam]
    yi = np.clip(np.asarray(y, float), 0, 255)
    m = -np.minimum(np.minimum(1.402 * v, -0.344136 * u - 0.714136 * v), 1.772 * u)
    x = np.maximum(yi - m, 0)
    g = np.zeros(h.shape)
    for f in (CHROME, BLUE):
        codes, primary, secondary = shapes[f]
        i = (x[..., None] >= np.asarray(codes)).sum(axis=-1)
        g = np.where(fam == f, np.clip(np.asarray(secondary, float)[i] + np.asarray(primary, float)[i] * x / 256,
                                       0, 255), g)
    return np.minimum(kappa * amount * sc / 256 * g / 256, yi)
