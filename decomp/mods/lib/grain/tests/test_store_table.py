"""The store's table at small strengths (AUTO's, about 16 to 48): dithered deltas (store.c store_table) make the
grain's sd rise at every strength step instead of holding across ranges, as deltas rounded to nearest did."""
import numpy as np
import pytest

from tools.film_grain.host import Engine

WIDTH, HEIGHT, LUMA, SIZE_LARGE = 1024, 1024, 128, 2
# The dither's own variance, in code squared: a delta floored after an offset of (k + 0.5) / 16 of a step.
DITHER_VARIANCE = 1 / 6
TOLERANCE = 0.05


@pytest.fixture(scope='module')
def sd():
    engine = Engine()
    flat = np.full((HEIGHT, WIDTH * 2), LUMA, np.uint8)

    def measure(strength):
        grained = engine.apply(flat, WIDTH, strength, SIZE_LARGE, seed=99)
        return float((grained.reshape(HEIGHT, -1, 4)[:, :, :2].astype(float) - LUMA).std())
    return measure


def test_sd_rises_at_every_strength(sd):
    found = [sd(strength) for strength in range(16, 49)]
    assert all(b > a for a, b in zip(found, found[1:])), np.round(found, 3)


def test_sd_follows_the_strength(sd):
    """Against the unrounded law's sd (a strength where rounding is negligible, scaled) plus the dither's variance."""
    per_strength = sd(1024) / 1024
    for strength in range(16, 49):
        expected = np.hypot(per_strength * strength, np.sqrt(DITHER_VARIANCE))
        assert abs(sd(strength) / expected - 1) < TOLERANCE, (strength, sd(strength), expected)
