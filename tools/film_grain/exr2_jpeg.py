"""EXR II JPEG luma as fujimod's emulator models the encoder (crates/emulator-image-codecs/src/jpeg.rs): an integer
Chen DCT whose row pass keeps full precision and whose column pass rounds at each stage, then round-half-up
quantization. Decoded with a float inverse DCT; chroma is not modeled.

libjpeg's symmetric DCT rounds both axes alike, so a libjpeg re-encode misses the body's horizontal response to grain
at the rounding scale: for WEAK SMALL on the X-E2S 1.11 sky it predicts lag-1 h 0.224 / v 0.252 where the emulator
saves 0.128 / 0.291; this model predicts 0.159 / 0.256.
"""
import numpy as np

K = np.arange(8)
IDCT = np.sqrt(2 / 8) * np.cos((2 * K[None, :] + 1) * K[:, None] * np.pi / 16)
IDCT[0] /= np.sqrt(2)


def _round(v, s):
    return (v + (1 << (s - 1))) >> s


def _odd(a4, a5, a6, a7, s):
    return (_round(a4 * 6393 + a7 * 32138, s), _round(a6 * 27246 - a5 * 18205, s),
            _round(a5 * 27246 + a6 * 18205, s), _round(a7 * 6393 - a4 * 32138, s))


def _pass(x, column):
    """jpeg.rs pass over the last axis of x (..., 8)."""
    e = [x[..., i] + x[..., 7 - i] for i in range(4)]
    d = [x[..., i] - x[..., 7 - i] for i in range(4)]
    o = [None] * 8
    if column:
        e, d = [_round(v, 1) for v in e], [_round(v, 1) for v in d]
        t0, t1 = _round(e[0] + e[3], 1), _round(e[1] + e[2], 1)
        o[0], o[4] = _round(t0 + t1, 4), _round(t0 - t1, 4)
        p, m = _round(e[0] - e[3], 1), _round(e[1] - e[2], 1)
        o[2], o[6] = _round(p * 21407 + m * 8867, 18), _round(p * 8867 - m * 21407, 18)
        u1, u2 = _round(d[1] - d[2], 2), _round(d[1] + d[2], 2)
        a, b = _round(d[3] * 23170, 16), _round(d[0] * 23170, 16)
        halves, s = [_round(v, 1) for v in (a + u1, a - u1, b - u2, b + u2)], 17
    else:
        o[0], o[4] = (e[0] + e[1] + e[2] + e[3]) << 3, (e[0] + e[3] - e[1] - e[2]) << 3
        p, m = e[0] - e[3], e[1] - e[2]
        o[2], o[6] = _round(p * 21407 + m * 8867, 11), _round(p * 8867 - m * 21407, 11)
        a, b = _round(d[3] * 23170, 8), _round(d[0] * 23170, 8)
        t1, t2 = (d[1] - d[2]) << 6, (d[1] + d[2]) << 6
        halves, s = [a + t1, a - t1, b - t2, b + t2], 18
    o[1], o[3], o[5], o[7] = _odd(*halves, s)
    return np.stack(o, axis=-1)


def fdct(blocks):
    """Coefficients of integer (..., 8, 8) blocks (rows y, columns x), in JPEG units (DC is 8 times the mean)."""
    rows = _pass(np.asarray(blocks, dtype=np.int64), False)
    return np.swapaxes(_pass(np.swapaxes(rows, -1, -2), True), -1, -2)


def luma(y, table):
    """Encode and decode a luma plane (height and width multiples of 8) with a 64-entry natural-order table."""
    h, w = y.shape
    blocks = np.asarray(y, dtype=np.int64).reshape(h // 8, 8, w // 8, 8).swapaxes(1, 2) - 128
    q = np.asarray(table, dtype=np.int64).reshape(8, 8)
    coefficients = np.floor_divide(fdct(blocks) + q // 2, q) * q
    pixels = np.clip(np.round(IDCT.T @ coefficients @ IDCT + 128), 0, 255)
    return pixels.swapaxes(1, 2).reshape(h, w)

