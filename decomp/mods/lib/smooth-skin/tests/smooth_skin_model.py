"""Numpy model of lib/smooth-skin (x70_smooth_skin.h), bit-exact with the C: the bands and the gate at quarter
resolution, the correction added at full resolution.

Used by the C test and the walkthroughs. LEVELS holds the
fitted law per level: per band (coarse, middle, fine) the share s removed where the local variance is 0 and the
variance e (luma^2) at which half of that is removed. gates() turns them into the C's tables."""
import numpy as np

GATES = 64
# Fitted on the X-E2S plane (4896 px), 2026-11-22: the X100VI 1.31 texture probe's PROVIA OFF / WEAK / STRONG
# conversions (texture kept per octave on half the textured colors, and the slanted edges) together with batch 3's
# studio portrait (texture kept on and off the skin, a 1200 px crop).
LEVELS = {
    'WEAK': ((0.3410, 0.5260, 0.1657), (21.63, 14.62, 8.015)),
    'STRONG': ((0.9643, 0.8866, 0.2421), (7.678, 49.49, 19.75)),
}


def box_sum(a, radius):
    """Sum over a (2r+1)^2 square, replicated borders."""
    n = 2*radius + 1
    c = np.pad(np.pad(a.astype(np.int64), radius, mode='edge').cumsum(0).cumsum(1), ((1, 0), (1, 0)))
    h, w = a.shape
    return c[n:n+h, n:n+w] - c[:h, n:n+w] - c[n:n+h, :w] + c[:h, :w]


def box_q4(luma, radius):
    """Q4 box mean, rounded as the C."""
    n = 2*radius + 1
    return (box_sum(luma, radius)*round(2**20/(n*n)) + 32768) >> 16


def gate_index(v):
    """Table index of a local variance: v below 16, then four steps per octave up to 65535."""
    v = np.asarray(v, np.int64)
    n = np.floor(np.log2(np.maximum(v, 1))).astype(np.int64)
    return np.where(v < 16, v, 16 + (n - 4)*4 + ((v >> np.maximum(n - 2, 0)) & 3))


def gate_variance(i):
    """The middle of index i's variance range."""
    i = np.asarray(i)
    n = (i - 16)//4 + 4
    return np.where(i < 16, i, (4 + (i - 16) % 4)*2.0**(n - 2) + 2.0**(n - 3))


def gates(level):
    """(3, GATES) band gains in 1/128 per variance index, band 0 the coarsest."""
    v = gate_variance(np.arange(GATES)).astype(float)
    return np.array([np.rint(128*(1 - s*e/(e + v))) for s, e in zip(*LEVELS[level])]).astype(np.int64)


def half(luma):
    """Sum of each 2 x 2 block (the last row repeated when the height is odd): (ceil(h / 2), w / 2), 0..1020."""
    y = luma.astype(np.int64)
    if y.shape[0] % 2:
        y = np.vstack([y, y[-1:]])
    return y[0::2, 0::2] + y[1::2, 0::2] + y[0::2, 1::2] + y[1::2, 1::2]


def quarter(luma):
    """Q, the sum of each 4 x 4 block (0..4080, the Q4 mean), as the 2 x 2 sums of H with H's last row and column
    repeated when odd; and the spread (sum of (4 H - Q)^2 over the block's four H + 512) >> 10, in luma^2."""
    h = half(luma)
    if h.shape[0] % 2:
        h = np.vstack([h, h[-1:]])
    if h.shape[1] % 2:
        h = np.hstack([h, h[:, -1:]])
    q = h[0::2, 0::2] + h[1::2, 0::2] + h[0::2, 1::2] + h[1::2, 1::2]
    d = 4 * h - np.repeat(np.repeat(q, 2, 0), 2, 1)
    spread = ((d * d).reshape(q.shape[0], 2, q.shape[1], 2).sum((1, 3)) + 512) >> 10
    return q, spread


R9, R25 = 7282, 2621          # round(2^16 / 9), round(2^16 / 25): the 3 x 3 and 5 x 5 means of Q
GATE_R9 = 455                 # round(2^12 / 9): the gate's 3 x 3 mean
PHASES = ((-1, 3, 5), (-1, 1, 7), (0, 7, 1), (0, 5, 3))     # per y % 4: first cell offset, weights in 1/8


def up(a, height, width):
    """64 x the bilinear 4x of a quarter-resolution plane: each pixel takes the two nearest cells per axis with
    weights 3 / 5, 1 / 7, 7 / 1, 5 / 3 by its phase (cell centers at 4 i + 1.5), borders replicated. No rounding."""
    def axis(n, cells):
        i = np.arange(n) >> 2
        off, w0, w1 = (np.array(c)[np.arange(n) & 3] for c in zip(*PHASES))
        return np.clip(i + off, 0, cells - 1), np.clip(i + off + 1, 0, cells - 1), w0, w1
    y0, y1, wy0, wy1 = axis(height, a.shape[0])
    x0, x1, wx0, wx1 = axis(width, a.shape[1])
    v = wy0[:, None] * a[y0] + wy1[:, None] * a[y1]
    return wx0[None, :] * v[:, x0] + wx1[None, :] * v[:, x1]


def bands(luma):
    """At quarter resolution: Q (B2), B4 and B8 (Q4 means over 12 x 12 and 20 x 20 pixels), the coarse and middle
    correction D = -((128 - k0) (B4 - B8) + (128 - k1) (Q - B4)) per level, and the gate index per 4 x 4 block from
    V = min((3 x 3 sum of (((Q - B8)^2 + 128) >> 8) + spread) 455 + 2^11) >> 12, 65535)."""
    q, spread = quarter(luma)
    b4 = (box_sum(q, 1) * R9 + 32768) >> 16
    b8 = (box_sum(q, 2) * R25 + 32768) >> 16
    d = q - b8
    v = np.minimum((box_sum(((d * d + 128) >> 8) + spread, 1) * GATE_R9 + 2048) >> 12, 65535)
    return q, b4, b8, gate_index(v)


def apply_luma(luma, level):
    """Y' = clamp(Y + ((up(D) - (128 - k2) (1024 Y - up(Q)) + 2^16) >> 17), 0, 255), k2 of the pixel's block."""
    h, w = luma.shape
    q, b4, b8, i = bands(luma)
    k = gates(level)
    d = -((128 - k[0][i]) * (b4 - b8) + (128 - k[1][i]) * (q - b4))
    c = np.repeat(np.repeat(128 - k[2][i], 4, 0), 4, 1)[:h, :w]
    y = luma.astype(np.int64)
    e = up(d, h, w) - c * (1024 * y - up(q, h, w))
    return np.clip(y + ((e + 65536) >> 17), 0, 255).astype(np.uint8)


def apply_packed(packed, level):
    """packed: (height, pairs, 4) uint8 Y0 Y1 Cb Cr; chroma unchanged."""
    out = packed.copy()
    luma = packed[:, :, :2].reshape(packed.shape[0], -1)
    out[:, :, :2] = apply_luma(luma, level).reshape(packed.shape[0], -1, 2)
    return out
