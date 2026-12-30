"""Tone comparisons must use the same scene, independently of brightness."""
import unittest
from importlib import import_module
import numpy as np

log_look = import_module('decomp.mods.f-log.walkthroughs.lcd').log_look


class ToneComparisonTests(unittest.TestCase):
    def images(self):
        luminance = np.linspace(0, 240, 48 * 72).reshape(48, 72)
        stock = np.repeat(luminance[:, :, None], 3, axis=2)
        return stock, 80 + .4 * stock

    def test_log_shape_keeps_the_scene_structure(self):
        stock, log = self.images()
        result = log_look(stock, log)
        self.assertGreater(result['scene_rank_correlation'], .99)

    def test_different_framing_cannot_pass_by_lifting_and_compressing_tones(self):
        stock, log = self.images()
        with self.assertRaisesRegex(AssertionError, 'same scene framing'):
            log_look(stock, log[::-1])

    def test_shadow_lift_does_not_require_the_bright_center_to_increase(self):
        stock, _ = self.images()
        stock[12:36, 18:54] += 40
        log = 60 + .35 * stock
        self.assertLess(log[24, 36, 0], stock[24, 36, 0])
        result = log_look(stock, log)
        self.assertGreater(result['log_shadow'], result['stock_shadow'] + 12)
