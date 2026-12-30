"""Color-negative film model, its fixed-point reference and a standard inverter.

The single source of the numbers in `tables.generated.c` (generate.py) and of
the tests and review sheets. Every function is pure numpy.

Film (C-41-like). A positive value p (sRGB-encoded, 0..1, per channel) stands
for a relative scene exposure e = (lin(p) + eps) / (1 + eps), with
eps = 1 / (10**PAPER_RANGE - 1): the positive's black is a flare level
PAPER_RANGE decades below its white. The negative's density above the film
base is a straight line in log exposure:

    D_c = gamma_c * (log10(e) + PAPER_RANGE)        0 at black, gamma_c * PAPER_RANGE at white

on an orange-masked base whose transmittance (base and fog) is BASE * 10**-FOG
per channel. A scanner lit for the clear base records
S_c = SCAN * base_c * 10**-D_c (linear light) and writes it sRGB-encoded. The
scan level puts the base's red at SCAN_TOP of 255, so the base never clips and
the densest blue (a positive white) stays well above 0.

Inversion (`invert`, the negadoctor / Negative Lab Pro scheme): linearize the
scan, divide by the sampled film base, take density log10(base / scan), set
each channel's black and white points from its own percentiles of an 8 x 8
preview (auto levels), then print through a paper of PAPER_RANGE decades:
lin = (10**(PAPER_RANGE * x) - 1) / (10**PAPER_RANGE - 1).
"""
import numpy as np

# Film and scan.
GAMMA = (0.58, 0.62, 0.66)          # R, G, B layer contrast (C-41 is about 0.6; blue highest)
BASE = (0.80, 0.50, 0.30)           # orange-mask base transmittance
FOG = (0.02, 0.06, 0.10)            # dye stain and fog density on top of the base
PAPER_RANGE = 2.0                   # decades from print black to white (paper Dmax about 2)
SCAN_TOP = 240                      # the base's red in the scan, of 255: highlight headroom

# Fixed point (negative.c). Each channel has a table indexed by its positive
# code + LUT_OFFSET: the YCbCr -> RGB reconstruction of a full-range BT.601
# pair reaches -227 and 480, and outside 0..255 the code clamps. An entry is
# two words, a = Y << 16 | Cb and b = Cr: the channel's share of its pixel's
# Y and of its pair's Cb and Cr, in 1/256 code (chroma half per pixel),
# biased so that every field and every sum of six stays inside 0..65535 and
# the biases round. Shares add with plain 32-bit adds; nothing multiplies.
LUT_OFFSET = 232
LUT_SIZE = 720
SCAN_MAX = 254                      # scan codes cap here
KR, KG_CB, KG_CR, KB = 359, 88, 183, 454          # 1.402, 0.344136, 0.714136, 1.772 in Q8
Y_COEF = (77, 150, 29)                             # 0.299, 0.587, 0.114 in Q8 (sum 256)
CB_COEF = (-43, -85, 128)                          # Q8, sum 0
CR_COEF = (128, -107, -21)                         # Q8, sum 0
CHROMA_BIASES = 128*256+128                        # a pair's chroma biases: offset 128, rounding


def decode(p):
    """sRGB-encoded 0..1 -> linear light."""
    p = np.asarray(p, np.float64)
    return np.where(p <= 0.04045, p/12.92, ((np.maximum(p, 0)+0.055)/1.055)**2.4)


def encode(lin):
    """Linear light -> sRGB-encoded 0..1."""
    lin = np.clip(np.asarray(lin, np.float64), 0, None)
    return np.where(lin <= 0.0031308, lin*12.92, 1.055*lin**(1/2.4)-0.055)


def base_transmittance():
    return np.array(BASE)*10**-np.array(FOG)


def scan_gain():
    return float(decode(SCAN_TOP/255)/base_transmittance()[0])


def flare():
    return 1/(10**PAPER_RANGE-1)


def density(p):
    """Density above the base, per channel, of positive values p (..., 3)."""
    eps = flare()
    e = (decode(p)+eps)/(1+eps)
    return np.array(GAMMA)*(np.log10(e)+PAPER_RANGE)


def scan(p):
    """Linear scan of the negative of positive values p (..., 3)."""
    return scan_gain()*base_transmittance()*10**-density(p)


def negative(p):
    """sRGB-encoded scan (0..1) of the negative of positive values p (..., 3)."""
    return encode(scan(p))


def scan_codes():
    """(3, 256) float: per channel, positive code -> scan code (0..SCAN_MAX)."""
    codes = np.arange(256)/255.
    return np.minimum(negative(np.repeat(codes[:, None], 3, axis=1))*255, SCAN_MAX).T.copy()


def chroma_biases(coefficients):
    """Per channel, the bias of a chroma field: each channel with a negative
    coefficient lifts its field to 0 or more, and the first of them takes the
    rest of half the pair's CHROMA_BIASES."""
    need = [-(-max(0, -w)*SCAN_MAX//2) for w in coefficients]
    first = next(c for c, w in enumerate(coefficients) if w < 0)
    need[first] += CHROMA_BIASES//2-sum(need)
    assert need[first] >= 0
    return need


def tables():
    """(3, LUT_SIZE, 2) uint32: per channel, positive code + LUT_OFFSET -> (a, b)."""
    codes = np.clip(np.arange(LUT_SIZE)-LUT_OFFSET, 0, 255)
    n = scan_codes()[:, codes]
    cb_bias, cr_bias = chroma_biases(CB_COEF), chroma_biases(CR_COEF)
    out = np.empty((3, LUT_SIZE, 2), np.int64)
    for c in range(3):
        y = np.rint(Y_COEF[c]*n[c]).astype(np.int64)+(128 if c == 0 else 0)
        cb = np.rint(CB_COEF[c]*n[c]/2).astype(np.int64)+cb_bias[c]
        cr = np.rint(CR_COEF[c]*n[c]/2).astype(np.int64)+cr_bias[c]
        out[c, :, 0] = y << 16 | cb
        out[c, :, 1] = cr
    assert out.min() >= 0
    return out.astype(np.uint32)


def chroma_offsets(cb, cr):
    """Table offsets of R, G and B from the pair's Cb and Cr (0..255)."""
    cb, cr = np.asarray(cb, np.int64)-128, np.asarray(cr, np.int64)-128
    return (KR*cr) >> 8, ((-KG_CB*cb) >> 8)+((-KG_CR*cr) >> 8), (KB*cb) >> 8


# ---- The camera's packed Y0 Y1 Cb Cr pairs (full-range BT.601), bit-exact with negative.c. ----

def negate_packed(packed):
    """(h, pairs, 4) uint8 -> the same shape, as negative.c computes it."""
    t = tables().astype(np.int64)
    q = packed.astype(np.int64)
    y0, y1 = q[..., 0]+LUT_OFFSET, q[..., 1]+LUT_OFFSET
    dr, dg, db = chroma_offsets(q[..., 2], q[..., 3])
    a0 = t[0, y0+dr, 0]+t[1, y0+dg, 0]+t[2, y0+db, 0]
    a1 = t[0, y1+dr, 0]+t[1, y1+dg, 0]+t[2, y1+db, 0]
    b = (t[0, y0+dr, 1]+t[1, y0+dg, 1]+t[2, y0+db, 1]
         + t[0, y1+dr, 1]+t[1, y1+dg, 1]+t[2, y1+db, 1])
    assert a0.max(initial=0) < 1 << 32 and a1.max(initial=0) < 1 << 32 and b.max(initial=0) < 1 << 16
    out = np.empty_like(packed)
    out[..., 0] = a0 >> 24
    out[..., 1] = a1 >> 24
    out[..., 2] = (a0+a1) >> 8 & 255
    out[..., 3] = b >> 8
    return out


def word(rgb):
    """RGB 0..255 -> a packed word (two equal pixels)."""
    y, _, cb, cr = (int(v) for v in pack(np.array([[rgb, rgb]], np.float64))[0, 0])
    return y | y << 8 | cb << 16 | cr << 24


def negate_word(value):
    pair = np.array([[[value & 255, value >> 8 & 255, value >> 16 & 255, value >> 24 & 255]]], np.uint8)
    o = negate_packed(pair)[0, 0]
    return int(o[0]) | int(o[1]) << 8 | int(o[2]) << 16 | int(o[3]) << 24


def word_rgb(value):
    """A packed word's first pixel -> RGB 0..255 (float)."""
    y, cb, cr = value & 255, (value >> 16 & 255)-128, (value >> 24 & 255)-128
    return np.array([y+1.402*cr, y-.344136*cb-.714136*cr, y+1.772*cb])


def pack(rgb):
    """RGB (h, w, 3) uint8 -> (h, w/2, 4) Y0 Y1 Cb Cr, chroma averaged over the pair (4:2:2)."""
    rgb = np.asarray(rgb, np.float64)
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    y = .299*r+.587*g+.114*b
    cb = 128+(-.168736*r-.331264*g+.5*b)
    cr = 128+(.5*r-.418688*g-.081312*b)
    out = np.empty((rgb.shape[0], rgb.shape[1]//2, 4), np.float64)
    out[..., 0], out[..., 1] = y[:, 0::2], y[:, 1::2]
    out[..., 2] = (cb[:, 0::2]+cb[:, 1::2])/2
    out[..., 3] = (cr[:, 0::2]+cr[:, 1::2])/2
    return np.clip(np.rint(out), 0, 255).astype(np.uint8)


def unpack(packed):
    """(h, pairs, 4) -> RGB (h, w, 3) uint8."""
    h, pairs, _ = packed.shape
    y = np.empty((h, pairs*2), np.float64)
    y[:, 0::2], y[:, 1::2] = packed[..., 0], packed[..., 1]
    cb = np.repeat(packed[..., 2].astype(np.float64)-128, 2, axis=1)
    cr = np.repeat(packed[..., 3].astype(np.float64)-128, 2, axis=1)
    rgb = np.stack([y+1.402*cr, y-.344136*cb-.714136*cr, y+1.772*cb], -1)
    return np.clip(np.rint(rgb), 0, 255).astype(np.uint8)


# ---- Standard inversion (what Negative Lab Pro / darktable negadoctor do). ----

PREVIEW = 8                         # auto levels read an 8 x 8 box preview, not single noisy pixels


def preview(image, size=PREVIEW):
    """(h, w, ...) -> the mean of each size x size block."""
    image = np.asarray(image, np.float64)
    h, w = image.shape[0]//size*size, image.shape[1]//size*size
    return image[:h, :w].reshape(h//size, size, w//size, size, *image.shape[2:]).mean(axis=(1, 3))


def sample_base(scan8, rebate=None):
    """The film base, linear: the rebate's median when given (a boolean mask),
    else each channel's 99.95th percentile of the preview (the clearest film)."""
    scan8 = np.asarray(scan8, np.float64)
    if rebate is not None:
        return np.median(decode(scan8/255.).reshape(-1, 3)[np.asarray(rebate).reshape(-1)], axis=0)
    return np.percentile(decode(preview(scan8)/255.).reshape(-1, 3), 99.95, axis=0)


def film_base():
    """The film base as the scanner records it, linear (a positive black)."""
    return scan_gain()*base_transmittance()


def film_levels():
    """Per channel (black, white) density above the base: the film's own
    range from a positive black to a positive white."""
    return [(0.0, g*PAPER_RANGE) for g in GAMMA]


def invert(scan8, base=None, low=0.1, high=99.9, paper=PAPER_RANGE, levels_from=None, levels=None):
    """Scan (h, w, 3) 0..255 -> positive RGB 0..1. Divide out the base, take
    density, set levels per channel (auto: percentiles `low`/`high` of the
    preview, over the blocks inside the `levels_from` mask when given; or
    explicit `levels`, a (black, white) density per channel), print through
    `paper` decades."""
    scan8 = np.asarray(scan8, np.float64)
    if base is None:
        base = sample_base(scan8)
    lin = np.maximum(decode(scan8/255.), 1e-6)
    d = np.log10(base/lin)
    if levels is None:
        small = np.log10(base/np.maximum(decode(preview(scan8)/255.), 1e-6))
        inside = np.ones(small.shape[:2], bool) if levels_from is None else preview(levels_from) == 1
        levels = [np.percentile(small[inside][:, c], [low, high]) for c in range(3)]
    out = np.empty_like(d)
    for c in range(3):
        lo, hi = levels[c]
        x = np.clip((d[..., c]-lo)/max(hi-lo, 1e-6), 0, 1)
        out[..., c] = (10**(paper*x)-1)/(10**paper-1)
    return encode(out)


# ---- Color difference and tone curves. ----

def lab(p):
    """sRGB-encoded 0..1 -> CIELAB (D65)."""
    m = np.array([[0.4124, 0.3576, 0.1805], [0.2126, 0.7152, 0.0722], [0.0193, 0.1192, 0.9505]])
    xyz = decode(p)@m.T/np.array([0.95047, 1.0, 1.08883])
    f = np.where(xyz > (6/29)**3, np.cbrt(xyz), xyz/(3*(6/29)**2)+4/29)
    return np.stack([116*f[..., 1]-16, 500*(f[..., 0]-f[..., 1]), 200*(f[..., 1]-f[..., 2])], -1)


def delta_e_2000(lab1, lab2):
    """CIEDE2000 (Sharma, Wu and Dalal 2005), elementwise."""
    l1, a1, b1 = lab1[..., 0], lab1[..., 1], lab1[..., 2]
    l2, a2, b2 = lab2[..., 0], lab2[..., 1], lab2[..., 2]
    c7 = ((np.hypot(a1, b1)+np.hypot(a2, b2))/2)**7
    g = 0.5*(1-np.sqrt(c7/(c7+25.0**7)))
    a1p, a2p = (1+g)*a1, (1+g)*a2
    c1p, c2p = np.hypot(a1p, b1), np.hypot(a2p, b2)
    h1p, h2p = np.degrees(np.arctan2(b1, a1p)) % 360, np.degrees(np.arctan2(b2, a2p)) % 360
    zero = c1p*c2p == 0
    dh = h2p-h1p
    dh = np.where(zero, 0, np.where(dh > 180, dh-360, np.where(dh < -180, dh+360, dh)))
    d_l, d_c = l2-l1, c2p-c1p
    d_h = 2*np.sqrt(c1p*c2p)*np.sin(np.radians(dh/2))
    l_m, c_m = (l1+l2)/2, (c1p+c2p)/2
    s = h1p+h2p
    h_m = np.where(zero, s, np.where(np.abs(h1p-h2p) <= 180, s/2, np.where(s < 360, (s+360)/2, (s-360)/2)))
    t = (1-0.17*np.cos(np.radians(h_m-30))+0.24*np.cos(np.radians(2*h_m))
         + 0.32*np.cos(np.radians(3*h_m+6))-0.20*np.cos(np.radians(4*h_m-63)))
    rot = 30*np.exp(-((h_m-275)/25)**2)
    r_c = 2*np.sqrt(c_m**7/(c_m**7+25.0**7))
    s_l = 1+0.015*(l_m-50)**2/np.sqrt(20+(l_m-50)**2)
    s_c, s_h = 1+0.045*c_m, 1+0.015*c_m*t
    r_t = -np.sin(np.radians(2*rot))*r_c
    return np.sqrt((d_l/s_l)**2+(d_c/s_c)**2+(d_h/s_h)**2+r_t*(d_c/s_c)*(d_h/s_h))


def tone_curves(positive8, inverted8, bins=16, minimum=200):
    """Per channel: for each bin of the positive's code, the mean inverted
    code (NaN where fewer than `minimum` pixels fall). (3, bins), and the bin centers."""
    positive8 = np.asarray(positive8).reshape(-1, 3)
    inverted8 = np.asarray(inverted8, np.float64).reshape(-1, 3)
    edges = np.linspace(0, 256, bins+1)
    curves = np.full((3, bins), np.nan)
    for c in range(3):
        index = np.digitize(positive8[:, c], edges)-1
        for b in range(bins):
            sel = index == b
            if sel.sum() >= minimum:
                curves[c, b] = inverted8[sel, c].mean()
    return curves, (edges[:-1]+edges[1:])/2
