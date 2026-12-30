"""Detail stage (sharpening) of the X70's photo development: the FFF44700 block.

Luma only (Cb and Cr bit-identical with the stage off), after the 9x9 luma filter
(FFF44500 bit 16; measured on dc-stock). Words (packer 0x9371e4):
a 7 x 7 octant-symmetric zero-sum kernel of ten signed 10-bit coefficients in order of
r^2 = 0, 1, 2, 4, 5, 8, 9, 10, 13, 18 (stock 256, 35, -51, -19, -20, 9, 2, 0, 0, 0); a
three-segment curve (knees 8, 48; slope/128 and offset 64/0, 140/-5, 0/48); a gain byte
(24); the parameter record FFF44748 (31, 16, 16, 0, ...) and its limits FFF44754
(64, 32). The parameter entries weight spatial rings of the kernel response; they
are not gain bins. The limits control a second weight indexed by |neighbor Y - Y|.

transfer() is exact on the flat-ramp probes (5070 / 5070
patches). detail() is exact on the observed stock
interior pixels, including texture. Call on luma including
its halo before cropping: replicating a captured crop's boundary cannot recover
the pixels the camera used outside that crop. Unmeasured parameter settings remain
extrapolations.
"""
import numpy as np

BASE = 0xfff44700
R2 = (0, 1, 2, 4, 5, 8, 9, 10, 13, 18)       # kernel coefficient order (squared radius)


def _signed(v, bits):
    v &= (1 << bits) - 1
    return v - (1 << bits) if v >> (bits - 1) else v


def _byte(words, offset, index, signed=False):
    v = words.get(BASE + offset, 0) >> (8*index) & 0xff
    return _signed(v, 8) if signed else v


def decode(words):
    """Fields of the detail block from {register address: word} (FFF44700..FFF44754),
    following hw_image_config_pack_words. Names are inferred."""
    w = lambda o: words.get(BASE + o, 0)
    coeffs = []
    for o in (0x4, 0x8, 0xc, 0x10, 0x14):
        coeffs += [_signed(w(o) & 0x3ff, 10), _signed(w(o) >> 16 & 0x3ff, 10)]
    return dict(
        mode=w(0) & 7,                                   # template mode 33: 0 off, 1, 2 (stock)
        mode32=w(0) >> 8 & 1,                            # template mode 32 (gain-byte block)
        coeffs=coeffs,
        thresholds=[_byte(words, 0x18, i) for i in range(3)],               # 50, 100, 150
        clamped_gains=[w(0x1c) >> (8*i) & 0x3f for i in range(4)],          # 0
        knees=[_byte(words, 0x20, 0), _byte(words, 0x20, 1)],               # 8, 48
        segments=[(_byte(words, 0x24, 0), _byte(words, 0x24, 1, True)),     # (slope /128, offset)
                  (_byte(words, 0x24, 2), _byte(words, 0x24, 3, True)),
                  (_byte(words, 0x28, 0), _byte(words, 0x28, 1, True))],
        gain=_byte(words, 0x2c, 0),                      # 24 at sharpness 0 (scan_compute_byte_gain)
        mode32_words=[w(0x30) & 0x1fff, w(0x30) >> 16 & 0x1fff, w(0x34) & 0xf],
        mode32_coeffs=[_byte(words, 0x38, i) for i in range(3)] +
                      [_byte(words, 0x3c + 4*(i // 4), i % 4, True) for i in range(8)],
        mode32_limits=[_byte(words, 0x44, 0), _byte(words, 0x44, 2)],
        params=[w(0x48) >> (8*i) & 0x1f for i in range(4)] + [w(0x4c) >> (8*i) & 0x1f for i in range(4)] +
               [w(0x50) >> (8*i) & 0x1f for i in range(2)],                 # 31, 16, 16, 0, ...
        limits=[_byte(words, 0x54, 0), w(0x54) >> 16 & 0x3f],               # 64, 32
    )


def kernel(coeffs):
    """7 x 7 kernel from the ten coefficients (r^2 order)."""
    c = dict(zip(R2, coeffs))
    i = np.arange(-3, 4)
    return np.vectorize(lambda r2: c.get(r2, 0))(i[:, None]**2 + i[None, :]**2).astype(np.int64)


def curve(x, decoded):
    """The three-segment curve on |x| (sign kept): segment k below knee k is
    (slope_k |x|) >> 7 + offset_k."""
    a = np.abs(np.asarray(x, np.int64))
    (s0, o0), (s1, o1), (s2, o2) = decoded['segments']
    k0, k1 = decoded['knees']
    y = np.where(a < k0, ((s0*a) >> 7) + o0, np.where(a < k1, ((s1*a) >> 7) + o1, ((s2*a) >> 7) + o2))
    return np.sign(x)*y


def correlate(y, k):
    """k correlated over y (2-D integer arrays), edges replicated."""
    r = k.shape[0]//2
    p = np.pad(np.asarray(y, np.int64), r, mode='edge')
    out = np.zeros(np.shape(y), np.int64)
    h, w = out.shape
    for i in range(k.shape[0]):
        for j in range(k.shape[1]):
            if k[i, j]:
                out += k[i, j]*p[i:i + h, j:j + w]
    return out


POS_ROUND, NEG_ROUND = 128, 184     # chosen representatives


def _transfer_response(x, decoded):
    """Transfer of the already rounded (and optionally averaged) kernel response."""
    a = np.where(x < 0, ~x, x)
    g = curve(a, decoded)*decoded['gain']
    return np.where(x < 0, -((g + NEG_ROUND) >> 8), (g + POS_ROUND) >> 8)


def transfer(h, decoded):
    """Signed luma change for kernel responses h (K * Y, Q8 kernel on 8-bit Y): exact on
    the flat-ramp RAFs (5 x 1014 patches). x is rounded
    (+32 >> 6); a negative x enters the curve as its ones' complement (~x = -x - 1);
    the curve output times the gain is rounded with 128 when positive and 184 when
    negative (>> 8)."""
    x = (np.asarray(h, np.int64) + 32) >> 6
    return _transfer_response(x, decoded)


def range_weights(limits):
    """Range weight by |dY| (8-bit luma difference to the center pixel): round(32 *
    exp(-dY^2 / upper)) for the limits (lower, upper) of FFF44754 (stock 64, 32; fitted
    and then exact). upper 0 turns the range weighting off
    (dg-lo), lower 0 the whole stage (dg-hi, dc-limits0). How lower scales the weights
    is not observable (the average is normalized); only 64 and 0 were measured.
    Other nonzero upper values are an extrapolation, not camera-validated."""
    import math
    lower, upper = limits
    if lower == 0:
        return np.zeros(256, np.int64)
    if upper == 0:
        return np.full(256, 32, np.int64)
    return np.array([int(math.floor(32*math.exp(-d*d/upper) + 0.5)) for d in range(256)], np.int64)


def averaged_response(y, decoded):
    """Kernel response x per pixel, then its average over the 7x7 window weighted by the
    parameter record (one weight per r^2 ring, same order as the kernel) times a range
    weight of |Y_q - Y_p| (range_weights); rounded half away from zero. Zero where every
    weight is zero."""
    y = np.asarray(y, np.int64)
    x = np.clip((correlate(y, kernel(decoded['coeffs'])) + 32) >> 6, -512, 511)     # signed 10 bits
    ring = dict(zip(R2, decoded['params']))
    g = range_weights(decoded['limits'])
    h, w = y.shape
    py, px = np.pad(y, 3, mode='edge'), np.pad(x, 3, mode='edge')
    num = np.zeros(y.shape, np.int64)
    den = np.zeros(y.shape, np.int64)
    for i in range(-3, 4):
        for j in range(-3, 4):
            v = ring.get(i*i + j*j, 0)
            if v:
                wt = v*g[np.abs(py[3 + i:3 + i + h, 3 + j:3 + j + w] - y)]
                num += wt*px[3 + i:3 + i + h, 3 + j:3 + j + w]
                den += wt
    q = (2*np.abs(num) + den)//np.maximum(2*den, 1)          # |average| rounded half up
    return np.where(den > 0, np.sign(num)*q, 0)


def detail(y, words):
    """The stage on 8-bit luma y (the luma filter's output): kernel response,
    range- and ring-weighted average of it, transfer.
    Supply a six-pixel halo for a general 7x7 parameter kernel
    (four pixels suffice for stock); edges of the supplied array are replicated."""
    d = decode(words)
    y = np.asarray(y, np.int64)
    if d['mode'] == 0:
        return y
    xa = averaged_response(y, d)
    dd = _transfer_response(xa, d)
    return np.clip(y + dd, 0, 255)
