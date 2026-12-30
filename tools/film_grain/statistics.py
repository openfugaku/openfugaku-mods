"""C9 sky-patch oracle and saved-JPEG acceptance bounds (no emulator).

Targets include bin quantization and block overlaps, not just FIR covariance.
Run ``python -m tools.film_grain.statistics --write`` to regenerate the
reference means in expected.generated.json.
"""
import json
import sys
from pathlib import Path

import numpy as np

LAGS = ('h1', 'h3', 'v1', 'v3')
# sd and lags per (GRAININESS, SIZE): reference means on a flat Y=180 sky,
# 512x384, absolute first row 600, local block origin, SEEDS, 64 pairs.
EXPECTED_PATH = Path(__file__).with_name('expected.generated.json')
EXPECTED = {tuple(labels.split()): stats for labels, stats in json.loads(EXPECTED_PATH.read_text()).items()}
FLOOR_SD, FLOOR_SD_SIGMA = 0.72, 0.045


def measure(luma, reference):
    """Shot minus OFF reference: sd and normalized axial covariances."""
    g = luma.astype(float) - reference
    g -= g.mean()
    variance = float((g * g).mean())
    if variance == 0:
        return dict(sd=0., **dict.fromkeys(LAGS, 0.))
    return dict(sd=float(g.std()), **{
        'h1': float((g[:, :-1] * g[:, 1:]).mean() / variance),
        'h3': float((g[:, :-3] * g[:, 3:]).mean() / variance),
        'v1': float((g[:-1] * g[1:]).mean() / variance),
        'v3': float((g[:-3] * g[3:]).mean() / variance),
    })


def without_floor(m, floor):
    """Subtract the independently measured OFF difference's covariance."""
    variance = m['sd'] ** 2 - floor['sd'] ** 2
    assert variance > 0, ('grain must exceed OFF variance', m, floor)
    return dict(sd=variance ** .5, **{
        key: (m[key] * m['sd'] ** 2 - floor[key] * floor['sd'] ** 2) / variance
        for key in LAGS})


def assert_grain(m, strength, size, *, floor=None, target=None):
    """Compare grain-only statistics, or a shot retaining the OFF noise floor.

    The target is the reference on a flat Y=180 sky (EXPECTED) unless one
    from reference_shot is given.

    JPEG allowances: sd +/-20% plus 0.05 luma; lag 1 +/-0.08;
    lag 3 +/-0.04. Each lag's h - v may differ from the target's by 0.06:
    reference_shot grains the decoded OFF shot, not the plane the body
    encodes, and misses the X-E2S 1.11's WEAK h1 - v1 by about 0.05 with
    either kernel set.
    Uncorrected shots additionally allow the measured OFF noise's variance
    share.
    """
    if target is None:
        target = EXPECTED[strength, size]
    if floor is not None:
        m = without_floor(m, floor)
    assert m['sd'] > 0, ('grain must be present', strength, size, m)
    share = 0. if floor is not None else (FLOOR_SD / m['sd']) ** 2
    expected_sd = target['sd'] if floor is not None else (target['sd'] ** 2 + FLOOR_SD ** 2) ** .5
    assert abs(m['sd'] - expected_sd) < .20 * target['sd'] + .05, (strength, size, 'sd', target, m)
    for key in LAGS:
        tolerance = (.08 if key[1] == '1' else .04) + share * abs(target[key])
        assert abs(m[key] - target[key]) < tolerance, (strength, size, key, tolerance, target, m)
    for lag, anisotropy in ((1, .13), (3, .025)):
        allowed = .06 + share * anisotropy
        difference = (m[f'h{lag}'] - m[f'v{lag}']) - (target[f'h{lag}'] - target[f'v{lag}'])
        assert abs(difference) < allowed, (strength, size, lag, target, m)
    return m


SEEDS = (1234, 9, 37, 71)
# Engine strength (Q4 luma sd) per GRAININESS and SIZE at ISO 800 and below (film-grain grain_exr2.h
# graininess_strength, iso_unit_q8, SMALL_Q8, LARGE_Q8).
STRENGTHS = {'WEAK': {'SMALL': 138, 'LARGE': 58}, 'STRONG': {'SMALL': 276, 'LARGE': 116}}
ENGINE_SIZES = {'SMALL': 1, 'LARGE': 2}


def _grained(luma, strength, size, seed, first, apply=None):
    """The reference engine (or apply, with reference.apply's arguments) on a luma block whose first row is absolute
    row first; strength in Q4 luma sd, size the engine's."""
    if apply is None:
        from .reference import apply
    height, width = luma.shape
    packed = np.full((height, 2 * width), 128, dtype=np.uint8)
    packed.reshape(height, width // 2, 4)[:, :, :2] = luma.reshape(height, width // 2, 2)
    out = apply(packed, width, strength, size, seed=seed, first=first)
    return out.reshape(height, width // 2, 4)[:, :, :2].reshape(height, width)


def reference_statistics():
    """EXPECTED: mean statistics over SEEDS on a flat Y=180 sky from row 600."""
    sky = np.full((384, 512), 180, dtype=np.uint8)
    return {(strength, size): {key: float(np.mean([
        measure(_grained(sky, STRENGTHS[strength][size], ENGINE_SIZES[size], seed, 600), sky)[key]
        for seed in SEEDS])) for key in ('sd', *LAGS)}
        for strength in STRENGTHS for size in ENGINE_SIZES}


def jpeg_luma(jpeg):
    """A JPEG's decoded Y, without a round trip through RGB."""
    from io import BytesIO
    from PIL import Image
    with Image.open(BytesIO(jpeg)) as image:
        image.draft('YCbCr', image.size)
        return np.asarray(image, dtype=np.uint8)[:, :, 0]


def reference_shot(strength, size, off_jpeg, quantization, box):
    """shot_target for GRAININESS strength and SIZE size on the OFF shot's
    decoded Y. The decode has lost part of the plane the body encoded, whose
    requantization under grain the saved shot carries (about 0.2 luma
    variance on the X70 1.10):
    prefer the plane itself (walkthroughs/shooting_menu.py _plane_luma)."""
    return shot_target(STRENGTHS[strength][size], ENGINE_SIZES[size], jpeg_luma(off_jpeg), (0, 0),
                       quantization, box)


def margin_box(box):
    """(left, top, right, bottom) around box (x, y, width, height): a 16-pixel-aligned margin keeps the camera's
    block grid."""
    x, y, width, height = box
    return x // 16 * 16 - 16, y // 16 * 16 - 16, -(-(x + width) // 16) * 16 + 16, -(-(y + height) // 16) * 16 + 16


def shot_target(strength, size, luma, origin, quantization, box, apply=None):
    """Target statistics for a saved grain shot's Y in box (x, y, width,
    height): the reference engine (strength in Q4 luma sd, engine size), or
    apply with its arguments, on the OFF luma, encoded with the grain shot's luma quantization table through
    the EXR II encoder model (exr2_jpeg) and compared with the same luma
    encoded alone. luma is uint8 with luma[0, 0] at origin (x, y) and
    covers margin_box(box). Grain amplitude follows luma, and a stock
    encoder requantizes a shot over its size budget: the X-E2S 1.11's
    7,990,272-byte output overflows at quality value 80 with STRONG and
    retries at 118, which smooths the grain."""
    from . import exr2_jpeg
    x, y, width, height = box
    left, top, right, bottom = margin_box(box)
    region = np.asarray(luma, dtype=np.uint8)[top - origin[1]:bottom - origin[1], left - origin[0]:right - origin[0]]
    rows, columns = slice(y - top, y - top + height), slice(x - left, x - left + width)
    base = exr2_jpeg.luma(region, quantization[0])[rows, columns]
    samples = []
    for seed in SEEDS:
        grained = region.copy()
        grained[rows, columns] = _grained(region[rows, columns], strength, size, seed, y, apply)
        samples.append(measure(exr2_jpeg.luma(grained, quantization[0])[rows, columns], base))
    return {key: float(np.mean([m[key] for m in samples])) for key in ('sd', *LAGS)}

if __name__ == '__main__':
    found = reference_statistics()
    for labels, stats in found.items():
        print(*labels, {key: round(value, 6) for key, value in stats.items()})
    if '--write' in sys.argv:
        EXPECTED_PATH.write_text(json.dumps({' '.join(labels): {key: round(value, 3) for key, value in stats.items()}
                                             for labels, stats in found.items()}, indent=2) + '\n')
