"""Python reference for film_toe.h: the same integer arithmetic, written independently of the C."""
import numpy as np

BODY_WIDTHS = (64, 64, 128, 256, 512, 1024, 2048)
ROW_WIDTHS = (4, 4, 8, 16, 32, 64, 128, 256, 512, 512, 512, 1024, 1024)


def bezier(points, widths, x):
    """emulator.film_stage.bezier: t in 9 bits, rounded; past the last segment, the last point."""
    p = [int(v) for v in points]
    x = np.asarray(x, np.int64)
    out = np.full(x.shape, p[-1], np.int64)
    start = 0
    for k, n in enumerate(widths):
        m = (x >= start) & (x < start + n)
        t = ((x[m] - start) << 9) // n
        u = 512 - t
        out[m] = (u**3*p[3*k] + 3*u*u*t*p[3*k + 1] + 3*u*t*t*p[3*k + 2] + t**3*p[3*k + 3] + (1 << 26)) >> 27
        start += n
    return out


def curve(segments, points, x):
    return bezier(points, [16 << (w & 7) for w in segments], x)


def row(anchors, h, s, split):
    """film_toe_row: anchors (4, 40) at -2, 0, +2, +4; h, s in half steps."""
    a = np.asarray(anchors, np.int64)
    out = []
    for i in range(40):
        t = min(max((s if i < split else h) + 4, 0), 12)
        low = 2 if t >= 8 else t // 4
        n = t - 4*low
        out.append(int((a[low, i]*(4 - n) + a[low + 1, i]*n + 2) >> 2))
    return out


def gray_luma(u14):
    r = np.asarray(u14, np.int64) >> 6
    return (((306*r) >> 7) + ((601*r) >> 7) + ((117*r) >> 7) + 4) >> 3


def lookup(gain, segments, points, film_segments, film_points, carried):
    """film_toe_lookup -> (luma (256,), chroma (256,), changed)."""
    b = np.arange(4096, dtype=np.int64)
    x = np.minimum(b*bezier(gain, BODY_WIDTHS, b) >> 9, 4095)
    e = np.minimum(b*bezier(carried, ROW_WIDTHS, b) >> 5, 4095*16)
    at, part = e >> 4, e & 15
    low = curve(film_segments, film_points, at)
    high = np.where(part > 0, curve(film_segments, film_points, at + 1), low)
    truth = (low*(16 - part) + high*part + 8) >> 4
    own = curve(segments, points, x)
    y = np.minimum(gray_luma(own), 255)
    count = np.bincount(y, minlength=256)
    total = np.bincount(y, weights=truth - own, minlength=256).astype(np.int64)
    reached = np.flatnonzero(count)
    mean = np.zeros(256, np.int64)
    for c in reached:           # the mean difference, halves away from zero
        n, t = int(count[c]), int(total[c])
        difference = (t + n//2)//n if t >= 0 else -((-t + n//2)//n)
        mean[c] = min(max(64*int(c) + 32 + difference, 0), 16383)
    first, last = int(reached[0]), int(reached[-1])
    for c in range(first):
        mean[c] = max(int(mean[first]) - (first - c)*64, 0)
    for c in range(last + 1, 256):
        mean[c] = min(int(mean[last]) + (c - last)*64, 16383)
    for lo, hi in zip(reached[:-1], reached[1:]):
        for c in range(lo + 1, hi):
            mean[c] = (mean[lo]*(hi - c) + mean[hi]*(c - lo) + (hi - lo)//2)//(hi - lo)
    luma = np.minimum(np.maximum.accumulate(mean >> 6), 255)
    center = 64*np.arange(256) + 32
    chroma = np.clip((mean*256 + center//2)//center, 128, 512)
    chroma[:2] = 256
    return luma.astype(np.uint8), chroma.astype(np.uint16), bool((luma != np.arange(256)).any() or (chroma != 256).any())


def span(luma, chroma):
    """(first, last) of film_toe_table: the lumas the lookup changes lie between them; (255, 0) for the identity."""
    moved = np.flatnonzero((np.asarray(luma) != np.arange(256)) | (np.asarray(chroma) != 256))
    return (int(moved[0]), int(moved[-1])) if len(moved) else (255, 0)


def pairs(words, luma, chroma):
    """film_toe_pairs on (n, 4) Y0 Y1 Cb Cr bytes: a pair with both lumas outside span() on one side is kept."""
    q = np.asarray(words, np.int64)
    first, last = span(luma, chroma)
    kept = ((q[:, 0] > last) & (q[:, 1] > last)) | ((q[:, 0] < first) & (q[:, 1] < first))
    k = np.asarray(chroma, np.int64)[(q[:, 0] + q[:, 1]) >> 1]
    c = np.clip(128 + (((q[:, 2:] - 128)*k[:, None] + 128) >> 8), 0, 255)
    out = np.concatenate([np.asarray(luma, np.int64)[q[:, :2]], c], 1)
    out[kept] = q[kept]
    return out.astype(np.uint8)
