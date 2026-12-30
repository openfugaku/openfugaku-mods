"""Spatial stages of the RAW conversion's development pass around the X-Trans demosaic:
front end, lone-pixel correction, demosaic, crop,
the exact color path (film_stage.develop), then the region block's 9x9 luma filter.

Established (camera RAW conversions of edge and demosaic test images; neutral
film words, dither and detail stage off):

- Crop: output (x, y) = raw (x + 24, y + 16).
- The "9-tap ringing" of every edge is the photo engine's luma filter, template mode 16
  (FFF44500 bit 16, builder scan_compute_ten_bit_coefficients 0x1098cb0): a 9x9
  octant-symmetric Q10 kernel of 15 coefficients in FFF44504..20 (stock 804 99 13 -71 -9
  6 41 5 -3 2 -17 -2 1 -1 0, sum 1024), applied to luma after the tone curve. The kernel
  is exact (least squares on dm2-g-f: every coefficient within 0.1); its input carries
  bits below the 8-bit level, so on 8-bit input luma_filter() is 99.2 % exact.
- Lateral CA (FFF41000, emulator/film_ca.py): it moves the 8-bit R
  and B after the color path's dithered rounding, so it belongs
  between film_stage.develop's RGB and the luma filter; develop() here assumes it off.
  Bit 0 is the enable;
  with it clear responses are position-independent. A zeroed profile is not off (+-1
  level differences by region remain).
- Noise reduction (FFF44010/14) changes nothing on impulses and edges, only on texture.
- demosaic_clean() is the best current model of the clean setting (thresholds maximum,
  restoration 0), not bit-exact: the measured G-site luminance filter (99.4-99.6 % within the
  rounding window on plan-36 boards), the four R/B-site direction estimates with a learned
  stand-in selector (select_learned; the camera's rule is open),
  and color as luminance times a smoothed color ratio.
- The demosaic itself is not modeled exactly: demosaic_stand_in() is exact only for flat color
  and flat neutral input (with the luma filter: 15475116 of 15980544 luma pixels of the
  probe-ca-bit board). Measured (exact pre-filter images): a green impulse comes out
  neutral (R = G = B) at about 0.48 of its height at its own pixel (55 of 113 levels),
  block greens also 27 at their two outward non-green neighbors; a red impulse spreads
  over about 9 x 9 in red with G = B (23 at the site); noise texture is non-linear and
  lowers the mean by 1.2 - 1.7 levels of x.
- Lone green samples at low levels are clipped: the green-impulse output grows with the
  background L (raw above black) as about min(0.48 h, 3.2 L) for height h (dm-defect
  RAFs, coarse). lone_green() is a placeholder for the black-background case only.
- Constant-gain matched fields (demosaic13) preserve every active byte on three
  tested RAW boards. Restricted spatial laws use post-table 12-bit units; variable
  gain-table placement and the complete spatial mapping remain unresolved. The
  pipeline below remains a scaffold, not an exact spatial developer.
- Demosaic22..27 supply a computed point-restoration candidate: quantize the
  background reference to 16, use the G half-sum or full R/B sample, shift before
  absolute value, cap the coefficient at 255, then blend RGB toward the source
  vector. Only neutral G has a computed guide. Background/guide estimation for
  arbitrary images remains separate from develop().
"""
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path

import numpy as np

from emulator import film_stage

RAW_W, RAW_H = 4992, 3296
OUT_W, OUT_H = 4896, 3264
CROP = (24, 16)                 # output (0, 0) = raw (x 24, y 16)
BLACK, GAIN = 1023, 302         # FFF38004 black, FFF38054/58 gains of the neutral synthetic RAF
# rawpy raw_pattern of X70 RAFs (0 R, 1 G, 2 B) for the full buffer (raw_patterns.XTRANS).
XTRANS = np.array([[0, 2, 1, 2, 0, 1], [1, 1, 0, 1, 1, 2], [1, 1, 2, 1, 1, 0],
                   [2, 0, 1, 0, 2, 1], [1, 1, 2, 1, 1, 0], [1, 1, 0, 1, 1, 2]], np.uint8)
LUMA_ENABLE = (0xfff44500, 1 << 16)       # template mode 16
LUMA_WORDS = range(0xfff44504, 0xfff44524, 4)


@dataclass(frozen=True)
class DemosaicControls:
    """First-filter prefix, in serializer order (packer 0x93a264).

    The thirteen byte controls saturate to five bits; the following three weights
    are unsigned halfwords. Only the last two weights have a measured role: the
    two thresholds of FFF44228. The color controls of FFF4422c can change rounding
    on these probe boards, but also change saturated edges; they are not proved to
    be rounding offsets. Decoding these fields does not model their algorithms.
    """
    byte_controls: tuple[int, ...]
    weight: int
    thresholds: tuple[int, int]
    colour_controls: tuple[int, int, int]


def demosaic_controls(still):
    """Decode FFF44214..2c without assigning unmeasured meanings to the controls."""
    layout = ((0xfff44214, 4), (0xfff44218, 3), (0xfff4421c, 2), (0xfff44220, 4))
    controls = tuple((still[address] >> (8*i)) & 31 for address, n in layout for i in range(n))
    return DemosaicControls(
        controls, still[0xfff44224] & 0xffff,
        (still[0xfff44228] & 0xffff, (still[0xfff44228] >> 16) & 0xffff),
        tuple((still[0xfff4422c] >> (8*i)) & 31 for i in range(3)),
    )


def cfa(height=RAW_H, width=RAW_W, y0=0, x0=0):
    """CFA color (0 R, 1 G, 2 B) of raw rows y0.. and columns x0..."""
    return XTRANS[(np.arange(y0, y0 + height) % 6)[:, None], (np.arange(x0, x0 + width) % 6)[None, :]]


def front_end(raw, black=BLACK, gains=(GAIN, GAIN, GAIN), y0=0, x0=0):
    """14-bit white-balanced samples w = ((raw - black) * gain) >> 8, per CFA colour."""
    raw = np.asarray(raw, np.int64)
    g = np.asarray(gains, np.int64)[cfa(*raw.shape, y0, x0)]
    return (np.maximum(raw - black, 0)*g) >> 8


def black_green_centre_candidate_x(w, green_control=16):
    """Candidate color-path x at a green impulse center on neutral black.

    The candidate retains Q2 before multiplying the FFF4422c middle byte. Controls
    0,16,31 fit 828 demosaic8 observations; 512-w boundaries fit demosaic9. This is
    not a native RAW defect correction or a general demosaic. Other contexts and
    controls remain unproved: demosaic11 has 40/320 misses at control 1 and 20/320
    at control 24. These counts use table gain 512. develop() does not use it.
    """
    w = np.asarray(w, np.int64)
    return (((w*(w >> 9)) >> 6)*green_control) >> 6


def neutral_green_guide_candidate_x(background_x, center_x, ratio_bits=10):
    """Restricted neutral single-G-center model, in post-table 12-bit units.

    With the G color control zero, a floored average is divided by the background
    in fixed point, capped just below four, then multiplied back. Demosaic14
    selects Q10 among these floored-ratio hypotheses: Q9 and Q11+ fail the high
    background sweeps. This identifies a restricted mapping, not physical divider
    width. The b=0 output is established, not the hardware's divide-by-zero
    implementation. Not used by develop().
    """
    b = np.asarray(background_x, np.int64)
    c = np.asarray(center_x, np.int64)
    level = (b+c) >> 1
    scale = 1 << ratio_bits
    ratio = np.floor_divide(level*scale, b, out=np.zeros_like(level), where=b > 0)
    ratio = np.minimum(ratio, 4*scale-1)
    return (b*ratio) >> ratio_bits


def black_green_restoration_candidate_x(center_x, green_control=16):
    """Coefficient-first candidate for a single G center on zero background.

    Input is post-table 12-bit x at gain 512. Quantize the coefficient before
    multiplying the sample; this fixes the earlier control-1/control-24 misses.
    Demosaic16 matches 59,380 uniquely recovered black-center values; 460 upper
    signatures remain censored. The earlier plan-14 high-control discrepancy
    also involved curve-end behavior. The broader
    neutral point candidate below covers tested nonzero backgrounds. Neither
    is in develop().
    """
    x=np.asarray(center_x,np.int64)
    coefficient=((x>>7)*green_control)>>2
    return (x*coefficient)>>8


def point_coefficient_bin_candidate_x(background_source_x, center_source_x, source_color):
    """Isolated-point coefficient bin in post-table 12-bit units (R=0,G=1,B=2).

    Demosaic22 selects a background reference floored to multiples of 16.
    G uses the floored source/background half-sum. Demosaic27 selects the full
    source sample for R/B. Subtract the reference, shift the signed difference,
    THEN take absolute value. This is observed arithmetic, not a hardware layout.
    Demosaic25 retains the reference in selected-G observations with all thirteen
    prefix controls zero, and with byte 0 at 2 or 5. This excludes a literal
    2**byte0 reference width on those interventions, not all prefix dependence.
    It does not estimate the background of an arbitrary image.
    """
    b,c,color=np.broadcast_arrays(np.asarray(background_source_x,np.int64),np.asarray(center_source_x,np.int64),np.asarray(source_color,np.int64))
    if np.any((color<0)|(color>2)):raise ValueError('source color must be R=0, G=1 or B=2')
    reference=(b>>4)<<4
    level=np.where(color==1,(b+c)>>1,c)
    return np.abs((level-reference)>>6)


def point_restoration_rgb_candidate_x(background_rgb_x, center_source_x, guide_rgb_x, source_color, color_control=16):
    """Restore an isolated source sample toward its known RGB source vector.

    The guide is supplied, not interpolated here. Tested with stock prefix,
    maximum thresholds and constant gain 512. Demosaic27 extends the G-point
    rule to R/B and selects a coefficient cap of 255. R/B tests use
    independently measured all-zero-restoration guides; G tests also retain
    R/B controls 16/8. Signed final shift floors toward minus infinity.
    This does not estimate backgrounds or guides. Not used by develop().
    """
    b,guide=np.broadcast_arrays(np.asarray(background_rgb_x,np.int64),np.asarray(guide_rgb_x,np.int64))
    if b.ndim==0 or b.shape[-1]!=3:raise ValueError('RGB inputs need a final axis of length three')
    c=np.broadcast_to(np.asarray(center_source_x,np.int64),b.shape[:-1]);color=np.broadcast_to(np.asarray(source_color,np.int64),b.shape[:-1])
    if np.any((color<0)|(color>2)):raise ValueError('source color must be R=0, G=1 or B=2')
    control=np.asarray(color_control,np.int64)
    if np.any((control<0)|(control>31)):raise ValueError('color control must fit five bits')
    target=b.copy();np.put_along_axis(target,color[...,None],c[...,None],axis=-1)
    background=np.take_along_axis(b,color[...,None],axis=-1)[...,0]
    coefficient=np.minimum(255,(point_coefficient_bin_candidate_x(background,c,color)*control)>>2)
    return guide+(((target-guide)*coefficient[...,None])>>8)


def neutral_green_point_rgb_candidate_x(background_x, center_x, green_control=16):
    """Computed RGB candidate at an isolated G point on a neutral background.

    Guide and coefficient both come from b,c; no per-point coefficient fit.
    This closes the measured neutral-center arithmetic, not the spatial model.
    The background/centre and settings scope are as documented above.
    """
    b,c=np.broadcast_arrays(np.asarray(background_x,np.int64),np.asarray(center_x,np.int64))
    guide=neutral_green_guide_candidate_x(b,c)
    return point_restoration_rgb_candidate_x(np.repeat(b[...,None],3,-1),c,np.repeat(guide[...,None],3,-1),1,green_control)


def _neighbor_max(a):
    """Largest of the 8 neighbors of every sample, edges replicated."""
    p = np.pad(a, 1, mode='edge')
    h, w = a.shape
    out = np.full(a.shape, np.iinfo(a.dtype).min, a.dtype)
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            if dy or dx:
                np.maximum(out, p[1 + dy:1 + dy + h, 1 + dx:1 + dx + w], out=out)
    return out


def lone_green(w, y0=0, x0=0, ratio=2, residual=64):
    """Placeholder lone-pixel rule for green samples (not measured): a green sample more
    than `ratio` times the largest green among its 8 neighbors (and above it) is set to
    that neighbor plus `residual`. Reproduces only +2359 on 0 (one output level left)."""
    w = np.asarray(w, np.int64)
    c = cfa(*w.shape, y0, x0)
    green = c == 1
    top = _neighbor_max(np.where(green, w, -1))
    hit = green & (top >= 0) & (w > ratio*top) & (w > top + residual)
    return np.where(hit, top + residual, w)


def demosaic_neutral(w):
    """Stand-in demosaic: every channel equals the sample. Exact for neutral flat input
    only."""
    w = np.asarray(w, np.int64)
    return np.stack([w, w, w], -1)


def _nearest_offsets():
    """For each tile phase (y, x) and color, the offset (dy, dx) of the nearest sample of
    that color (smallest distance, then lowest dy, dx)."""
    out = np.zeros((6, 6, 3, 2), int)
    cand = sorted(((dy, dx) for dy in range(-2, 3) for dx in range(-2, 3)), key=lambda d: (d[0]**2 + d[1]**2, d))
    for y in range(6):
        for x in range(6):
            for c in range(3):
                out[y, x, c] = next(d for d in cand if XTRANS[(y + d[0]) % 6, (x + d[1]) % 6] == c)
    return out


def demosaic_stand_in(w, y0=0, x0=0):
    """Stand-in demosaic for checks, not the camera's algorithm: each channel takes its
    nearest sample, except in neutral areas (the 5 x 5 window's smallest and largest
    sample are the same for all three colors), where every channel is the pixel's own
    sample. Exact for flat color and flat neutral input."""
    from scipy.ndimage import maximum_filter, minimum_filter
    w = np.asarray(w, np.int64)
    h, wd = w.shape
    p = np.pad(w, 2, mode='edge')
    off = _nearest_offsets()
    yy = (np.arange(y0, y0 + h) % 6)[:, None]
    xx = (np.arange(x0, x0 + wd) % 6)[None, :]
    rows = np.arange(h)[:, None] + 2
    cols = np.arange(wd)[None, :] + 2
    near = np.stack([p[rows + off[yy, xx, c, 0], cols + off[yy, xx, c, 1]] for c in range(3)], -1)
    c = cfa(h, wd, y0, x0)
    lo = [minimum_filter(np.where(c == k, w, 1 << 30), 5, mode='nearest') for k in range(3)]
    hi = [maximum_filter(np.where(c == k, w, -1), 5, mode='nearest') for k in range(3)]
    neutral = (lo[0] == lo[1]) & (lo[1] == lo[2]) & (hi[0] == hi[1]) & (hi[1] == hi[2])
    return np.where(neutral[..., None], w[..., None], near)


# Measured stencils at one phase per site class, as (dy, dx, weight in
# sixty-fourths). G sites: output luminance (R+2G+B)/4 is this fixed filter on any texture.
G_ISOLATED = ((0, 2), ((0, 0, 32), (0, -1, 4), (0, 1, 4), (-2, 0, 4), (2, 0, 4),
                       (-1, 0, 4), (1, 0, 4), (0, -2, 4), (0, 2, 4)))
G_BLOCK = ((1, 1), ((0, 0, 32), (0, 1, 8), (-1, -1, 4), (1, -2, 2), (2, 0, 2),
                    (-1, 0, 8), (1, 1, 4), (0, -2, 2), (2, -1, 2)))
# R site (0, 0): Y = (R + 2 G_est + B_est)/4 with B_est = (2B(0,1) + B(-1,-1) + B(1,-1))/4 and
# G_est one of four direction estimates (two G taps each, weights summing to 1).
RB_SITE = (0, 0)
RB_OTHER = ((0, 1, 2), (-1, -1, 1), (1, -1, 1))
DIRECTIONS = ('V', 'H', 'A', 'D')
RB_G = {'V': ((-1, 0, 2), (1, 0, 2)), 'H': ((0, -1, 3), (0, 2, 1)),
        'A': ((-1, 1, 3), (2, -2, 1)), 'D': ((1, 1, 3), (-2, -2, 1))}
_DIHEDRAL = [np.array(m) for m in (((1, 0), (0, 1)), ((1, 0), (0, -1)), ((-1, 0), (0, 1)), ((-1, 0), (0, -1)),
                                   ((0, 1), (1, 0)), ((0, 1), (-1, 0)), ((0, -1), (1, 0)), ((0, -1), (-1, 0)))]


def _phase_map(source, target, reach=6):
    """A dihedral map M and R/B exchange taking the CFA around phase `source` onto the CFA
    around phase `target` (checked out to Chebyshev distance `reach`), or None."""
    swap = np.array([2, 1, 0])
    offs = np.array([(dy, dx) for dy in range(-reach, reach + 1) for dx in range(-reach, reach + 1)])
    here = XTRANS[(source[0] + offs[:, 0]) % 6, (source[1] + offs[:, 1]) % 6]
    for exchange in (False, True):
        for m in _DIHEDRAL:
            t = offs @ m.T
            there = XTRANS[(target[0] + t[:, 0]) % 6, (target[1] + t[:, 1]) % 6]
            if np.array_equal(there, swap[here] if exchange else here):
                return m, exchange
    return None


def _move(taps, m):
    return tuple((int(m[0] @ (dy, dx)), int(m[1] @ (dy, dx)), wt) for dy, dx, wt in taps)


def clean_stencils():
    """Per CFA phase (y, x): ('G', taps) or ('RB', other-color taps, {direction: G taps}, map),
    where map is the dihedral matrix taking canonical R(0,0) offsets to this phase's."""
    out = {}
    for y in range(6):
        for x in range(6):
            if XTRANS[y, x] == 1:
                for source, taps in (G_ISOLATED, G_BLOCK):
                    found = _phase_map(source, (y, x))
                    if found:
                        out[y, x] = ('G', _move(taps, found[0]))
                        break
            else:
                m, _ = _phase_map(RB_SITE, (y, x))
                out[y, x] = ('RB', _move(RB_OTHER, m), {d: _move(t, m) for d, t in RB_G.items()}, m)
            if (y, x) not in out:
                raise ValueError(f'no stencil maps onto phase {(y, x)}')
    return out


def select_least_g_difference(p, ys, xs, m):
    """Direction index per site: the estimate whose two G samples differ least (ties V, H,
    A, D). A stand-in: plan 38 rejects it as the camera's rule."""
    taps = [_move(RB_G[d], m) for d in DIRECTIONS]
    diff = [np.abs(p[ys + t[0][0], xs + t[0][1]] - p[ys + t[1][0], xs + t[1][1]]) for t in taps]
    return np.argmin(np.stack(diff, -1), -1)


# Stand-in learned selector: a
# linear score per direction on |x_i - x_j| >> 5 for pixel pairs up to 2 apart in the canonical
# 9 x 9 window. The camera's gate also quantizes differences in 32-unit steps (plan 40) but has
# terms this does not model; plan 37 textures: about 77 % of labeled sites.
SELECTOR_PAIRS = np.array([((py + 4)*9 + px + 4, (py + dy + 4)*9 + px + dx + 4)
                           for dy in range(0, 3) for dx in range(-2, 3) if dy > 0 or dx > 0
                           for py in range(-4, 5) for px in range(-4, 5)
                           if abs(py + dy) <= 4 and abs(px + dx) <= 4])
SELECTOR_FILE = Path(__file__).with_name('film_demosaic_selector.generated.npz')


def selector_features(windows):
    """(n, len(SELECTOR_PAIRS)) features of flattened canonical 9 x 9 windows."""
    windows = np.asarray(windows, np.int64)
    return (np.abs(windows[:, SELECTOR_PAIRS[:, 0]] - windows[:, SELECTOR_PAIRS[:, 1]]) >> 5).astype(np.float32)


@lru_cache(maxsize=1)
def _selector_model():
    model = np.load(SELECTOR_FILE)
    if not np.array_equal(model['pairs'], SELECTOR_PAIRS):
        raise ValueError(f'{SELECTOR_FILE.name} was fitted on different pairs; regenerate it')
    return model['coef'], model['intercept']


def select_learned(p, ys, xs, m):
    """Direction index per site from the fitted linear scores on the canonical window."""
    coef, intercept = _selector_model()
    offsets = np.array([(dy, dx) for dy in range(-4, 5) for dx in range(-4, 5)]) @ m.T
    ys, xs = np.broadcast_arrays(ys, xs)
    windows = np.stack([p[ys + dy, xs + dx] for dy, dx in offsets], -1)
    scores = selector_features(windows.reshape(-1, 81)) @ coef.T + intercept
    return np.argmax(scores, -1).reshape(ys.shape)


def _period_pad(w, n=6):
    """Extend by n (a multiple of 6) samples on each side with period-6 copies, keeping the CFA."""
    w = np.concatenate([w[:n], w, w[-n:]], 0)
    return np.concatenate([w[:, :n], w, w[:, -n:]], 1)


def clean_luminance(w, y0=0, x0=0, select=select_learned):
    """Luminance (R+2G+B)/4 in sixty-fourths at every sample of w (rows y0.., columns x0..)."""
    w = np.asarray(w, np.int64)
    h, wd = w.shape
    p = _period_pad(w)
    out = np.zeros((h, wd), np.int64)
    for (py, px), stencil in clean_stencils().items():
        ys = np.arange((py - y0) % 6, h, 6)[:, None] + 6
        xs = np.arange((px - x0) % 6, wd, 6)[None, :] + 6
        if stencil[0] == 'G':
            y = sum(wt*p[ys + dy, xs + dx] for dy, dx, wt in stencil[1])
        else:
            _, other, g_taps, m = stencil
            g = np.stack([sum(wt*p[ys + dy, xs + dx] for dy, dx, wt in g_taps[d]) for d in DIRECTIONS], -1)
            pick = select(p, ys, xs, m)
            g = np.take_along_axis(g, pick[..., None], -1)[..., 0]
            y = 16*p[ys, xs] + 8*g + 4*sum(wt*p[ys + dy, xs + dx] for dy, dx, wt in other)
        out[ys - 6, xs - 6] = y
    return out


def demosaic_clean(w, y0=0, x0=0, select=select_learned, radius=4):
    """Best current model of the clean setting (thresholds maximum, restoration 0), not
    bit-exact: luminance from clean_luminance(), then each channel as Y * Cbar/Ybar with Cbar
    the mean of that color's samples within `radius` and Ybar = (Rbar + 2Gbar + Bbar)/4."""
    from scipy.ndimage import uniform_filter
    w = np.asarray(w, np.int64)
    h, wd = w.shape
    y = clean_luminance(w, y0, x0, select)/64
    c = cfa(h, wd, y0, x0)
    size = 2*radius + 1
    mean = [uniform_filter(np.where(c == k, w, 0).astype(np.float64), size, mode='mirror')
            / uniform_filter((c == k).astype(np.float64), size, mode='mirror') for k in range(3)]
    ybar = np.maximum((mean[0] + 2*mean[1] + mean[2])/4, 1e-9)
    return np.clip(np.floor(y[..., None]*np.stack(mean, -1)/ybar[..., None]), 0, 4095).astype(np.int64)


def luma_kernel(still):
    """The 9x9 Q10 luma-filter kernel from still-engine words {address: word}: 15
    signed 11-bit coefficients, two per word low half first, for the offsets (i, j),
    i <= j, in the order (0,0) (0,1) (1,1) (0,2) (1,2) (2,2) ... (4,4)."""
    def s11(v):
        return v - 0x800 if v & 0x400 else v
    c = [s11(h) for a in LUMA_WORDS for h in (still[a] & 0x7ff, still[a] >> 16 & 0x7ff)]
    order = [(i, j) for j in range(5) for i in range(j + 1)]
    coef = dict(zip(order, c))
    k = np.zeros((9, 9), np.int64)
    for dy in range(-4, 5):
        for dx in range(-4, 5):
            k[dy + 4, dx + 4] = coef[tuple(sorted((abs(dy), abs(dx))))]
    return k


LUMA_ROUND = 420      # (sum k*Y + 420) >> 10: best on 8-bit Y (dm2-g-f: 15853417 of 15980544)


def luma_filter(y, still, offset=LUMA_ROUND):
    """The luma filter on 8-bit Y (edges replicated): (sum k*Y + offset) >> 10, clipped
    to 0..255; Y unchanged when FFF44500 bit 16 is clear. The camera's input has at least
    two more bits than the 8-bit level (the demosaic's 14-bit output, inferred): on 8-bit
    input the rounding threshold is spread over fractions 0.55..0.65, so no offset is
    exact (dm2-{r,g} against dm2-{r,g}-f: 99.2 %)."""
    y = np.asarray(y, np.int64)
    address, bit = LUMA_ENABLE
    if not still[address] & bit:
        return y
    k = luma_kernel(still)
    p = np.pad(y, 4, mode='edge')
    h, w = y.shape
    acc = np.zeros(y.shape, np.int64)
    for dy in range(9):
        for dx in range(9):
            if k[dy, dx]:
                acc += k[dy, dx]*p[dy:dy + h, dx:dx + w]
    return np.clip((acc + offset) >> 10, 0, 255)


def develop(raw, registers, still, demosaic=demosaic_stand_in, lone=True):
    """(Y, Cb, Cr) of the output frame (OUT_H x OUT_W) for raw samples (RAW_H x RAW_W,
    masked columns as the camera holds them) under live film words `registers` and
    still-engine words `still` (the luma filter). Per-pixel chroma; the plane's chroma
    filtering is not modeled."""
    w = front_end(raw)
    if lone:
        w = lone_green(w)
    x0, y0 = CROP
    m = 4
    rgb = demosaic(w)[y0 - m:y0 + OUT_H + m, x0 - m:x0 + OUT_W + m]
    y, cb, cr = film_stage.develop(registers, rgb)
    return luma_filter(y, still)[m:-m, m:-m], cb[m:-m, m:-m], cr[m:-m, m:-m]
