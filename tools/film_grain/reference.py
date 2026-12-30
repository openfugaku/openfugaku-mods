"""Integer oracle for the template, block composition and luma deltas.

C division truncates toward zero; signed shifts round down. Keep both explicit.
The older AR floating-point fitting model remains in model.py.
"""
import math
import numpy as np

# The X100VI's unzoomed kernels (grain.c, kernels): Q7 taps of a symmetric five-tap filter along both axes,
# by engine size, and each size's template seed.
KERNELS = ((0, 0, 0), (128, -13, 6), (48, 28, 12), (48, 28, 12))
SEEDS = (0, 21, 150, 150)
AMPLITUDE = (0,) + (256,) * 11 + (248, 233, 211, 0)
# grain.c shape: Q8 taps by squared radius 0, 1, 2, 4, 5, 8, run over the innovations before the kernel.
SHAPE = (256, 12, -11, -5, -7, 0)
TAP = np.array([[5, 4, 3, 4, 5], [4, 2, 1, 2, 4], [3, 1, 0, 1, 3], [4, 2, 1, 2, 4], [5, 4, 3, 4, 5]])


def trunc(a, b):
    return (abs(a) // b) * (-1 if a < 0 else 1)


def template_bins(size, *, innovation_seed=None):
    state = SEEDS[size] if innovation_seed is None else innovation_seed
    values = []
    for _ in range(96 * 80):
        state ^= (state << 13) & 0xffffffff
        state ^= state >> 17
        state ^= (state << 5) & 0xffffffff
        values.append(trunc(((state >> 24) * 2 - 255) * 443, 256))     # uniform (grain.c uniform_q8)
    a = np.array(values, dtype=np.int64).reshape(80, 96)
    shaped = a.copy()
    w = np.array(SHAPE, dtype=np.int64)[TAP]
    shaped[4:, 4:] = sum(w[dy, dx] * a[4 - dy:80 - dy, 4 - dx:96 - dx] for dy in range(5) for dx in range(5)) >> 8
    a = shaped
    k0, k1, k2 = KERNELS[size]
    rows = k0 * a[:, 16:80] + k1 * (a[:, 15:79] + a[:, 17:81]) + k2 * (a[:, 14:78] + a[:, 18:82])
    t = (k0 * rows[14:78] + k1 * (rows[13:77] + rows[15:79]) + k2 * (rows[12:76] + rows[16:80])) >> 7
    mean = trunc(int(t.sum()), t.size)
    sd = math.isqrt(int(((t - mean)**2).sum()) // t.size) | 1
    q = np.array([trunc(int(v - mean) * 256, sd) for v in t.flat]).reshape(64, 64)
    return np.clip(np.trunc((q + 640) * 16 / 1280), 0, 15).astype(np.uint8)


def offsets(seed, block, band):
    h = ((seed * 2654435761) ^ (block * 2246822519) ^ (band * 3266489917)) & 0xffffffff
    h ^= h >> 15
    h = h * 2246822519 & 0xffffffff
    h ^= h >> 13
    return 2 * (h & 15), (((h >> 8) & 65535) * 31) >> 16


def mix(a, b, bins, w):
    center = lambda q: trunc((2 * int(q) + 1 - bins) * 640, bins)
    wa, wb = ((222, 128), (128, 222))[w]
    v = (wa * center(a) + wb * center(b)) >> 8
    return max(0, min(bins - 1, trunc((v + 640) * bins, 1280)))


def noise_row(tile, width, seed, band, r, pairs):
    bins0 = 8 if pairs == 64 else 4
    quantized = tile // np.tile([16 // bins0, 2], 32)
    out = np.empty(width, dtype=np.uint8)
    for block, start in enumerate(range(0, width, 32)):
        ox, oy = offsets(seed, block, band)
        n = min(32, width - start)
        out[start:start+n] = quantized[oy+r, ox:ox+n]
        if block:
            px, py = offsets(seed, block - 1, band)
            for k in range(min(2, n)):
                out[start+k] = mix(quantized[py+r, px+32+k], out[start+k], bins0 if k == 0 else 8, k)
    return out


def apply(data, width, strength, size, *, seed=1234, first=0, pairs=64, tile=None):
    tile = template_bins(size) if tile is None else tile
    out = data.copy()
    bins0 = 8 if pairs == 64 else 4
    for row in range(len(out)):
        y = first + row
        band, r = divmod(y, 32)
        noise = noise_row(tile, width, seed, band, r, pairs)
        if band and r < 2:
            above = noise_row(tile, width, seed, band-1, 32+r, pairs)
            noise = np.array([mix(a, b, bins0 if x % 2 == 0 else 8, r)
                              for x, (a, b) in enumerate(zip(above, noise))])
        for x in range(width):
            at = x // 2 * 4 + x % 2
            level = int(data[row, x // 2 * 4]) >> 4
            bins = bins0 if x % 2 == 0 else 8
            value = trunc((2 * int(noise[x]) + 1 - bins) * 640, bins)
            product = value * strength * AMPLITUDE[level]
            delta = (abs(product) + (1 << 19)) >> 20
            if abs(product) & 0xfffff == 1 << 19:
                delta &= ~1
            delta *= -1 if product < 0 else 1
            out[row, at] = max(0, min(255, int(data[row, at]) + delta))
    return out


def kernel_correlation(kernel, dx, dy):
    """Autocorrelation of white noise through SHAPE, then the kernel along both axes."""
    k0, k1, k2 = kernel
    taps = np.array((k2, k1, k0, k1, k2), dtype=float)
    f = np.zeros((9, 9))
    for i in range(5):
        for j in range(5):
            f[i:i + 5, j:j + 5] += np.array(SHAPE, dtype=float)[TAP] * taps[i] * taps[j]
    dx, dy = abs(dx), abs(dy)
    if dx > 8 or dy > 8:
        return 0.
    return float((f[:9 - dy, :9 - dx] * f[dy:, dx:]).sum() / (f * f).sum())


WINDOW_ROWS = np.arange(31)              # a block's template window: rows oy..oy+31, oy 0..30 (offsets)
WINDOW_COLUMNS = np.arange(0, 32, 2)     # columns ox..ox+31, ox 0, 2, .., 30
NEAR_BOUND = 0.03


def _pair_count(starts, n, d):
    """For each position p (0..n-1-d): how many 32-wide windows starting at `starts` hold both p and p + d."""
    p = np.arange(n - d)
    return ((starts[None, :] <= p[:, None]) & (p[:, None] + d <= starts[None, :] + 31)).sum(1).astype(float)


def lag_errors(tile, kernel, reach=32):
    """(largest error at lags 1 to 3, RMS error over every lag to `reach`) of the tile's autocorrelation against
    the kernel's, each pixel pair weighted by how many block windows hold it: the autocorrelation a still gets.
    The kernel's is 0 beyond lag 4; a template's own ringing repeats across the still with it."""
    a = tile.astype(float)
    n = len(a)
    w0 = np.outer(_pair_count(WINDOW_ROWS, n, 0), _pair_count(WINDOW_COLUMNS, n, 0))
    a = a - (w0 * a).sum() / w0.sum()
    variance = (w0 * a * a).sum() / w0.sum()
    near, every = [], []
    for dy in range(reach + 1):
        rows = _pair_count(WINDOW_ROWS, n, dy)
        for dx in range(-reach, reach + 1):
            if dy == 0 and dx <= 0:
                continue
            columns = _pair_count(WINDOW_COLUMNS, n, abs(dx))
            if dx >= 0:
                product, w = a[:n - dy, :n - dx] * a[dy:, dx:], np.outer(rows, columns)
            else:
                product, w = a[:n - dy, -dx:] * a[dy:, :n + dx], np.outer(rows, columns[::-1])
            if not w.sum():
                continue
            e = (w * product).sum() / w.sum() / variance - kernel_correlation(kernel, dx, dy)
            every.append(e)
            if max(abs(dx), dy) <= 3:
                near.append(e)
    return float(np.abs(near).max()), float(np.sqrt(np.mean(np.square(every))))


def best_seed(size):
    """The template seed whose window-weighted autocorrelation (lag_errors) is closest to the kernel's over every
    lag to 32, among those within NEAR_BOUND of it at lags 1 to 3. Run offline, never at shot time."""
    errors = {seed: lag_errors(template_bins(size, innovation_seed=seed), KERNELS[size]) for seed in range(1, 257)}
    return min((seed for seed, (near, _) in errors.items() if near <= NEAR_BOUND), key=lambda seed: errors[seed][1])
