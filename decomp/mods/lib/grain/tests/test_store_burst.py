"""A burst's frames share one store (film-grain renews it only outside continuous drive, lib/grain store.c
"Renewal"). Each frame reads it at offsets and orientations hashed from its own seed, so two frames' grain at the
same positions is as uncorrelated as when the store was renewed between them: no repeat from frame to frame.
At other offsets a patch of the store does reappear, but one frame already holds each store sample many times
(about 1,500 regions of 128 x 128 on a 6000 x 4000 plane read two 256 x 256 planes), so a second frame from the
same store repeats no more than either frame repeats itself, which test_store_law.py bounds.
Host engine, flat mid-gray luma, STRONG, both sizes."""
import unittest

import numpy as np

from tools.film_grain.host import Engine

WIDTH, HEIGHT, PITCH, STRENGTH = 4896, 256, 9888, 58
SMALL, LARGE = 1, 2
# (store, first frame, second frame) seeds.
SEEDS = ((0x5eed, 0xa11ce, 0xb0b), (0x1234, 0xc0ffee, 0xd00d))
# Correlation of two independent grain fields of this many pixels: within a few 1/sqrt(n), 0.0009 here. A repeated
# frame (the same layout seed on the same store) measures 1.
LIMIT = 0.006
# The largest normalized cross-correlation of two frames over every offset: test_store_law.py's bound on one
# frame's repeats (MAX_AUTOCORRELATION, MAX_MIRRORED). One frame against itself beyond 64 px measured 0.005-0.009
# here, a burst pair 0.005-0.007 and a renewed pair 0.003-0.006.
REPEAT_LIMIT, REPEAT_HEIGHT = 0.0125, 1024


def plane():
    return np.full((HEIGHT, PITCH), 128, np.uint8)


def grain(engine, size, seed):
    flat = plane()
    return (engine.apply(flat, WIDTH, STRENGTH, size, seed=seed).astype(np.int16) - flat)[:, 0:2 * WIDTH:2].ravel()


def correlation(a, b):
    return float(np.corrcoef(a, b)[0, 1])


class BurstStoreTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.engine = Engine()

    def fresh(self, size, store):
        """The store built from `store`, as when SIZE is chosen."""
        self.engine.lib.x70_grain_release()
        grain(self.engine, size, store)

    def test_frames_sharing_a_store_are_as_uncorrelated_as_frames_with_a_renewal_between(self):
        e = self.engine
        for size in (SMALL, LARGE):
            for store, first, second in SEEDS:
                self.fresh(size, store)
                one = grain(e, size, first)
                burst = correlation(one, grain(e, size, second))
                repeat = correlation(one, grain(e, size, first))
                self.fresh(size, store)
                one = grain(e, size, first)
                e.shot_done()                                  # renewed from the first frame's seed
                single = correlation(one, grain(e, size, second))
                with self.subTest(size=size, store=store):
                    self.assertLess(abs(burst), LIMIT, (burst, single))
                    self.assertLess(abs(single), LIMIT, (burst, single))
                    self.assertGreater(repeat, 0.99)

    def test_a_patch_reappearing_between_frames_repeats_no_more_than_one_frame(self):
        e = self.engine
        for size in (SMALL, LARGE):
            store, first, second = SEEDS[0]
            self.fresh(size, store)
            one, two = (tall_grain(e, size, seed) for seed in (first, second))
            with self.subTest(size=size):
                self.assertLess(largest_cross_correlation(one, two), REPEAT_LIMIT)


def tall_grain(engine, size, seed):
    flat = np.full((REPEAT_HEIGHT, PITCH), 128, np.uint8)
    g = (engine.apply(flat, WIDTH, STRENGTH, size, seed=seed).astype(np.int16) - flat)[:, 0:2 * WIDTH:2]
    return g - g.mean()


def largest_cross_correlation(a, b):
    """Over every circular offset, normalized by both fields' energy."""
    c = np.fft.irfft2(np.fft.rfft2(a) * np.conj(np.fft.rfft2(b)), a.shape)
    return float(np.abs(c).max() / np.sqrt((a * a).sum() * (b * b).sum()))


if __name__ == '__main__':
    unittest.main()
