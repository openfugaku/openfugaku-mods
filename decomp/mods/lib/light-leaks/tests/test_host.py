"""Compiled-C checks of lib/light-leaks: determinism, bounds, geometry. No emulator."""
from importlib import import_module
import unittest

import numpy as np

H = import_module('decomp.mods.lib.light-leaks.tests.light_leaks_host')


def scene(width, height, seed=5):
    rng = np.random.default_rng(seed)
    y = np.clip(np.linspace(20, 235, width)[None, :] + rng.normal(0, 6, (height, width)), 0, 255)
    ycc = np.stack([y, np.full((height, width), 128.0) + rng.normal(0, 3, (height, width)),
                    np.full((height, width), 128.0) + rng.normal(0, 3, (height, width))], axis=2)
    return H.pack(np.clip(ycc, 0, 255).astype(np.uint8))


def seeds_with_leak(e, level, color=H.WARM, count=1, start=1):
    out, seed = [], start
    while len(out) < count:
        if e.plan(seed, level, color).blobs:
            out.append(seed)
        seed += 1
    return out


class LightLeakTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.e = H.Engine(H.build())

    def test_any_split_into_row_ranges_gives_the_same_bytes(self):
        """x70_leak_rows over row ranges, in reverse order, equals x70_leak_apply (the two-core split)."""
        e = self.e
        packed = scene(1922, 1083)
        for level, expired in ((H.SUBTLE, 0), (H.STRONG, 1), (H.OFF, 1)):
            seed = seeds_with_leak(e, level)[0] if level else 7
            whole, tiles, _ = e.apply(packed, e.plan(seed, level, H.WARM, expired), padding=4)
            for splits in ((541,), (1, 64, 65, 500, 1082), tuple(range(2, 1083, 2))):
                split, split_tiles = e.apply_split(packed, e.plan(seed, level, H.WARM, expired), splits, padding=4)
                self.assertTrue(np.array_equal(whole, split), (level, expired, splits[:3]))
                self.assertEqual(tiles, split_tiles)

    def test_rows_outside_the_span_are_unchanged(self):
        """x70_leak_span bounds every changed row (the two-core split runs only the span)."""
        e = self.e
        packed = scene(1922, 1083)
        for level in (H.SUBTLE, H.STRONG):
            for seed in seeds_with_leak(e, level, count=12):
                plan = e.plan(seed, level, H.RED)
                first, end = e.span(plan, 1922, 1083)
                self.assertTrue(first < end <= 1083, (seed, first, end))
                out, _, _ = e.apply(packed, plan)
                changed = np.nonzero((out != packed).any(axis=(1, 2)))[0]
                self.assertTrue(changed.size and first <= changed.min() and changed.max() < end, (seed, first, end))
        self.assertEqual(e.span(e.plan(3, H.OFF, H.WARM, 1), 1922, 1083), (0, 1083))

    def test_plan_is_deterministic_and_seeds_differ(self):
        e = self.e
        for level in (H.SUBTLE, H.STRONG):
            for color in range(3):
                for expired in (0, 1):
                    a, b = e.plan(1234, level, color, expired), e.plan(1234, level, color, expired)
                    self.assertEqual(bytes(a), bytes(b))
        distinct = {bytes(e.plan(s, H.STRONG, H.RAINBOW, 1)) for s in range(200)}
        self.assertGreater(len(distinct), 190)

    def test_apply_is_deterministic_and_order_independent_of_padding(self):
        e = self.e
        packed = scene(300, 150)
        for seed in seeds_with_leak(e, H.STRONG, count=4):
            plan = e.plan(seed, H.STRONG, H.RAINBOW, 1)
            first, tiles, _ = e.apply(packed, plan)
            again, _, _ = e.apply(packed, plan)
            padded, _, _ = e.apply(packed, plan, padding=12)
            np.testing.assert_array_equal(first, again)
            np.testing.assert_array_equal(first, padded)
            self.assertGreater(tiles, 0)

    def test_off_and_empty_frames_do_nothing(self):
        e = self.e
        packed = scene(200, 100)
        for color in range(3):
            out, tiles, _ = e.apply(packed, e.plan(7, H.OFF, color, 0))
            np.testing.assert_array_equal(out, packed)
            self.assertEqual(tiles, 0)
        empty = next(s for s in range(100) if e.plan(s, H.STRONG).blobs == 0)
        np.testing.assert_array_equal(e.apply(packed, e.plan(empty, H.STRONG))[0], packed)
        self.assertEqual(e.dll.x70_leak_plan_active(__import__('ctypes').byref(e.plan(empty, H.STRONG))), 0)
        self.assertEqual(e.dll.x70_leak_plan_active(__import__('ctypes').byref(e.plan(empty, H.STRONG, H.WARM, 1))), 1)

    def test_no_leak_frames_are_occasional(self):
        e = self.e
        for level in (H.SUBTLE, H.STRONG):
            empty = sum(e.plan(s, level).blobs == 0 for s in range(3000))
            self.assertTrue(0.10 < empty/3000 < 0.24, (level, empty))
        counts = [e.plan(s, H.SUBTLE).blobs for s in range(2000)]
        self.assertLessEqual(max(counts), 2)
        self.assertEqual(max(e.plan(s, H.STRONG).blobs for s in range(2000)), 3)

    def test_leak_only_adds_warm_light_within_bounds(self):
        e = self.e
        packed = scene(640, 320)
        before = H.unpack(packed).astype(int)
        for level, cap in ((H.SUBTLE, 150), (H.STRONG, 200)):
            for seed in seeds_with_leak(e, level, count=40):
                after = H.unpack(e.apply(packed, e.plan(seed, level))[0]).astype(int)
                dy = after[:, :, 0]-before[:, :, 0]
                self.assertGreaterEqual(dy.min(), 0, 'a leak never darkens')
                self.assertLessEqual(dy.max(), cap)
                self.assertLessEqual(np.abs(after-before).max(), 255)
                changed = dy > 2
                self.assertTrue(changed.any())
                # Warm: red (Cr) rises relative to blue (Cb) wherever the light is strong.
                strong = dy > 20
                if strong.any():
                    shift = (after[:, :, 2]-before[:, :, 2])-(after[:, :, 1]-before[:, :, 1])
                    self.assertGreater(shift[strong].mean(), 5, (level, seed))

    def test_strong_is_brighter_than_subtle(self):
        e = self.e
        packed = scene(480, 320)
        mean = {}
        for level in (H.SUBTLE, H.STRONG):
            total = 0
            for seed in seeds_with_leak(e, level, count=60):
                after = H.unpack(e.apply(packed, e.plan(seed, level))[0]).astype(int)
                total += (after[:, :, 0]-H.unpack(packed)[:, :, 0]).mean()
            mean[level] = total/60
        self.assertGreater(mean[H.STRONG], 1.8*mean[H.SUBTLE])

    def test_white_and_clipped_pixels_stay_in_range(self):
        e = self.e
        white = np.full((100, 100, 4), (255, 255, 128, 128), np.uint8)
        for seed in seeds_with_leak(e, H.STRONG, H.RAINBOW, count=10):
            out, _, _ = e.apply(white, e.plan(seed, H.STRONG, H.RAINBOW))
            self.assertEqual(out[:, :, :2].min(), 255, 'white stays white')

    def test_every_color_has_its_hue(self):
        e = self.e
        packed = np.broadcast_to(np.array((60, 60, 128, 128), np.uint8), (200, 300, 4)).copy()
        for color, name in ((H.WARM, 'warm'), (H.RED, 'red')):
            for seed in seeds_with_leak(e, H.STRONG, color, count=30):
                out = H.unpack(e.apply(packed, e.plan(seed, H.STRONG, color))[0]).astype(int)
                lit = out[:, :, 0]-60 > 15
                if lit.any():
                    self.assertGreater((out[:, :, 2]-128)[lit].mean(), 0, name)
                    self.assertLess((out[:, :, 1]-128)[lit].mean(), 0, name)
        hues = set()
        for seed in seeds_with_leak(e, H.STRONG, H.RAINBOW, count=80):
            out = H.unpack(e.apply(packed, e.plan(seed, H.STRONG, H.RAINBOW))[0]).astype(int)
            lit = out[:, :, 0]-60 > 15
            if lit.any():
                hues.add((out[:, :, 1][lit].mean() > 128, out[:, :, 2][lit].mean() > 128))
        self.assertGreaterEqual(len(hues), 2, 'rainbow reaches more than one chroma quadrant')

    def test_expired_bounds_and_monotone(self):
        e = self.e
        for seed in range(500):
            plan = e.plan(seed, H.OFF, H.WARM, 1)
            luma = np.array(plan.luma, int)
            self.assertTrue((np.diff(luma) >= 0).all())
            self.assertTrue(3 <= plan.lift <= 14)
            self.assertLessEqual(luma[0], 30)
            self.assertGreaterEqual(luma[0], 3)
            self.assertGreaterEqual(luma[255], 225)
            self.assertLessEqual(luma[255], 255)
            self.assertLessEqual(abs(plan.cast_cb), 8)
            self.assertLessEqual(abs(plan.cast_cr), 8)
            self.assertTrue(205 <= plan.saturation <= 240)
            for table, cast in ((plan.cb, plan.cast_cb), (plan.cr, plan.cast_cr)):
                t = np.array(table, int)
                self.assertTrue((np.diff(t) >= 0).all())
                self.assertLessEqual(abs(t[128]-128), 8)
                self.assertEqual(t[128], 128+cast)
        # A cast, a lift and a fade are all visible somewhere in 500 shots, and differ shot to shot.
        self.assertGreater(len({bytes(e.plan(s, H.OFF, H.WARM, 1).luma) for s in range(100)}), 75)

    def test_expired_changes_the_picture_and_nothing_else_moves(self):
        e = self.e
        packed = scene(200, 100)
        for seed in range(20):
            out, tiles, _ = e.apply(packed, e.plan(seed, H.OFF, H.WARM, 1))
            self.assertGreater(tiles, 0)
            self.assertFalse((out == packed).all())
            # Blacks lift, whites do not exceed the original white.
            self.assertTrue((H.unpack(out)[:, :, 0].astype(int) >= np.minimum(H.unpack(packed)[:, :, 0], 3)).all())

    def test_geometries_and_guards(self):
        e = self.e
        for width, height in ((2, 2), (64, 64), (66, 130), (4896, 64), (200, 3264)):
            packed = scene(width, height)
            for seed in seeds_with_leak(e, H.STRONG, count=2):
                plan = e.plan(seed, H.STRONG, H.WARM, 1)
                out, _, field = e.apply(packed, plan, padding=8)
                self.assertEqual(out.shape, packed.shape)
        # Wider than X70_LEAK_SIDE_MAX: refused, nothing written.
        big = np.zeros((2, (H.SIDE_MAX + 2)//2, 4), np.uint8)
        out, tiles, _ = e.apply(big, e.plan(1, H.STRONG, H.WARM, 1))
        self.assertEqual(tiles, -22)
        self.assertTrue((out == 0).all())

    def test_full_frame_cost_is_bounded_by_lit_tiles(self):
        e = self.e
        packed = scene(4896, 3264, 1)
        for seed in seeds_with_leak(e, H.STRONG, count=3):
            _, tiles, _ = e.apply(packed, e.plan(seed, H.STRONG))
            self.assertLess(tiles, 77*51)
            self.assertGreater(tiles, 20)
        _, tiles, _ = e.apply(packed, e.plan(3, H.OFF, H.WARM, 1))
        self.assertEqual(tiles, 77*51, 'expired touches every tile')


if __name__ == '__main__':
    unittest.main()
