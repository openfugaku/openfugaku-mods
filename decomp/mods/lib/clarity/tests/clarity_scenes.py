"""Clarity test scenes (synthetic, seeded; no camera data)."""
import numpy as np


def pack(y, cb=128, cr=128):
    h, w = y.shape
    p = np.zeros((h, w//2, 4), np.uint8)
    p[:, :, 0], p[:, :, 1] = y[:, 0::2], y[:, 1::2]
    p[:, :, 2], p[:, :, 3] = cb, cr
    return p


def noise(width, height, seed=3):
    rng = np.random.default_rng(seed)
    packed = rng.integers(0, 256, (height, width//2, 4), dtype=np.uint8)
    return packed


def blobs(width, height, seed=5):
    """Smooth luma over the full range with edges, a ramp and a disk, random chroma."""
    rng = np.random.default_rng(seed)
    yy, xx = np.mgrid[0:height, 0:width]
    y = 128 + 90*np.sin(xx/37.0)*np.cos(yy/53.0) + rng.normal(0, 3, (height, width))
    y[(xx-width//3)**2 + (yy-height//2)**2 < (min(width, height)//5)**2] += 70
    y[:, width*2//3:] = np.linspace(0, 255, width - width*2//3)[None, :]
    y = np.clip(np.rint(y), 0, 255).astype(np.uint8)
    chroma = rng.integers(0, 256, (height, width//2, 2), dtype=np.uint8)
    p = pack(y)
    p[:, :, 2:] = chroma
    return p
