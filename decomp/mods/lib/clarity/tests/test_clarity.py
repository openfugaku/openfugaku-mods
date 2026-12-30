"""lib/clarity: bit-exact compiled C against the independent numpy reference,
plus the properties the algorithm promises. No emulator, camera or ARM."""
import unittest

import numpy as np

from decomp.mods.lib.clarity.tests import clarity_host as host
from decomp.mods.lib.clarity.tests import clarity_oracle as oracle
from decomp.mods.lib.clarity.tests import clarity_scenes as scenes

SIZES = ((2, 2), (6, 4), (34, 17), (130, 97), (258, 300), (612, 40), (614, 100), (1224, 40), (1226, 100), (2450, 70), (4896, 40))


class ClarityTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.engine = host.Engine(host.build())

    def test_weights_match_and_refuse_out_of_range(self):
        e = self.engine
        for value in range(-5, 6):
            status, table = e.gains(value)
            self.assertEqual(status, 0)
            self.assertTrue(np.array_equal(table, oracle.weights(value)), value)
        self.assertEqual(e.gains(6)[0], -22)
        self.assertEqual(e.gains(-6)[0], -22)
        self.assertEqual(oracle.weights(0).any(), False)
        self.assertEqual(e.gains(5)[1][[0, 5, 10, 11, 112, 113, 200, 254, 255]].tolist(),
                         [0, 25, 50, 50, 50, 49, 19, 0, 0])

    def test_prepared_tables_match_the_reference(self):
        e = self.engine
        i = np.arange(-256, 256)
        y, b = np.arange(256), np.arange(256)[:, None]
        for value in range(-5, 6):
            e.shot.tone_base = base = (3, 25, 0)[value % 3]
            self.assertEqual(e.dll.x70_clarity_prepare(value, host.ct.byref(e.shot)), 0)
            table = np.array(e.shot.table, np.int64)
            for r in range(10 * abs(value) + 1):
                self.assertTrue(np.array_equal(table[r], oracle.correction(np.sign(value) * r, i)), (value, r))
            w = oracle.weights(value)[np.minimum(y + base, 255)]
            expected = np.clip(y + oracle.correction(w, y - b), 0, 255)
            self.assertTrue(np.array_equal(np.array(e.shot.gray, np.int64), expected), value)
        self.assertEqual(e.dll.x70_clarity_prepare(6, host.ct.byref(e.shot)), -22)

    def test_the_knee_keeps_20_codes_and_halves_beyond(self):
        """0.9 of the detail up to 20 codes, half the excess beyond, odd, times w / 128 truncated."""
        i = np.arange(-255, 256)
        x = 0.9 * i
        knee = np.where(np.abs(x) <= 20, x, np.sign(x) * (np.abs(x) + 20) / 2)
        c = oracle.correction(50, i)
        self.assertTrue(np.array_equal(c, np.trunc(50 * knee / 128 + np.sign(knee) * 1e-9).astype(int)))
        self.assertTrue(np.array_equal(c, -c[::-1]))
        self.assertTrue(np.array_equal(oracle.correction(-50, i), -c))

    def test_cell_size_follows_the_source_not_the_output(self):
        e = self.engine
        for width, height, expect in ((4896, 3264, 5), (3456, 2304, 5), (2496, 1664, 5), (2448, 1632, 4),
                                      (1920, 1280, 4), (1226, 816, 4), (1224, 816, 3), (1222, 600, 3), (2, 2, 2)):
            self.assertEqual(e.shift(width, height), (0, expect), (width, height))
            self.assertEqual(oracle.shift_for(width, height), expect)
        for width, height in ((4898, 100), (4895, 100), (100, 3266), (0, 4)):
            self.assertEqual(e.shift(width, height)[0], -22)

    def test_c_equals_the_reference_for_every_setting(self):
        for width, height in SIZES:
            for scene in (scenes.noise(width, height), scenes.blobs(width, height)):
                for value in (-5, -2, -1, 0, 1, 3, 5):
                    out, b = self.engine.run(scene, value, padding=0 if width % 4 else 16)
                    expected, ref_b = oracle.apply(scene, value)
                    self.assertTrue(np.array_equal(b, ref_b), (width, height, 'base'))
                    self.assertTrue(np.array_equal(out, expected), (width, height, value))

    def test_the_picture_zoom_follows_the_saved_scale(self):
        """The still passes blur at the whole plane's zoom times the saved scale: the plane's own zoom when the
        picture is saved at its own size (28 mm, or a 35 or 50 mm crop with upscaling off), and the window's
        when the encoder scales a 35 or 50 mm window up to the plane."""
        zoom = self.engine.dll.x70_clarity_picture_zoom
        self.assertEqual(zoom(4896, 3264, 4096), oracle.frame_zoom(4896, 3264))
        self.assertEqual(zoom(4896, 3264, 0), oracle.frame_zoom(4896, 3264))
        self.assertEqual(zoom(3264, 3264, 4096), oracle.frame_zoom(4896, 3264))
        for window, scale in (((3916, 2612), 3279), ((2744, 1828), 2295)):
            self.assertLessEqual(abs(zoom(4896, 3264, scale) - oracle.frame_zoom(*window)), 2, window)

    def test_a_teleconverter_window_narrows_the_levels_bit_exactly(self):
        """The levels follow the 3:2 picture a raster covers: every level's radii match the reference at any
        frame zoom, a 35 or 50 mm window (1.25 or 1.79 times smaller) narrows them, and a 1:1 crop keeps them."""
        e = self.engine
        levels = (oracle.EDGE, oracle.FLAT, oracle.COARSE, oracle.MAP)
        for shift in (2, 3, 4, 5):
            for zoom in (4096, 3180, 2595, 2070, 1024):
                for variance in levels:
                    radii = (host.ct.c_uint*3)()
                    e.dll.x70_clarity_blur_radii(variance, shift, zoom, radii)
                    self.assertEqual(tuple(radii), oracle.blur_radii(variance, shift, zoom), (shift, zoom, variance))
        # 32-pixel cells: the full plane and both teleconverter windows.
        self.assertEqual([oracle.blur_radii(v, 5, oracle.frame_zoom(4896, 3264)) for v in levels],
                         [(1, 0, 0), (2, 1, 1), (4, 3, 3), (4, 3, 2)])
        self.assertEqual([oracle.blur_radii(v, 5, oracle.frame_zoom(2744, 1828)) for v in levels],
                         [(0, 0, 0), (1, 0, 0), (2, 2, 1), (2, 2, 0)])
        self.assertEqual(oracle.frame_zoom(3264, 3264), oracle.frame_zoom(4896, 3264))
        for width, height in ((3916, 120), (2744, 300), (1088, 1088)):   # 35 mm, 50 mm, 1:1 windows
            scene = scenes.blobs(width, height)
            out, b = e.run(scene, 4)
            expected, ref_b = oracle.apply(scene, 4)
            np.testing.assert_array_equal(b, ref_b)
            np.testing.assert_array_equal(out, expected)

    def test_whole_frame_size_equals_the_reference(self):
        scene = scenes.blobs(4896, 3264)
        for value in (-5, 5):
            out, b = self.engine.run(scene, value, padding=9888 - 4896*2)
            expected, ref_b = oracle.apply(scene, value)
            self.assertTrue(np.array_equal(b, ref_b))
            self.assertTrue(np.array_equal(out, expected))

    def test_any_split_of_the_rows_gives_the_same_bytes(self):
        scene = scenes.blobs(258, 300)
        whole, _ = self.engine.run(scene, 4)
        split, _ = self.engine.run(scene, 4, splits=[(0, 1), (1, 149), (150, 3), (153, 147)])
        self.assertTrue(np.array_equal(whole, split))
        single, _ = self.engine.run(scene, 4, splits=[(r, 1) for r in range(300)])
        self.assertTrue(np.array_equal(whole, single))

    def test_zero_and_flat_fields_are_unchanged_and_chroma_never_changes(self):
        scene = scenes.noise(130, 97)
        out, _ = self.engine.run(scene, 0)
        self.assertTrue(np.array_equal(out, scene))
        for level in (0, 1, 16, 17, 48, 100, 208, 240, 255):
            flat = scenes.pack(np.full((97, 130), level, np.uint8), 77, 201)
            for value in (-5, 5):
                out, b = self.engine.run(flat, value)
                self.assertTrue(np.array_equal(out, flat), (level, value))
                self.assertTrue(np.all(b == 256 * level))
        for value in (-5, 5):
            out, _ = self.engine.run(scenes.blobs(130, 97), value)
            self.assertTrue(np.array_equal(out[:, :, 2:], scenes.blobs(130, 97)[:, :, 2:]))

    def test_correction_is_bounded_and_tone_protected(self):
        scene = scenes.noise(258, 300, seed=9)
        top = np.stack(oracle.tones(scene), -1)
        for value in (-5, 5):
            out, _ = self.engine.run(scene, value)
            delta = out[:, :, :2].astype(int) - scene[:, :, :2]
            self.assertLessEqual(abs(delta).max(), 48)
            self.assertTrue(np.all(delta[(top == 0) | (top == 255)] == 0), 'a tone of 0 or 255 is protected')

    def test_large_edges_move_the_base_toward_the_fine_level(self):
        y = np.full((256, 4896), 20, np.uint8)
        y[:, 2448:] = 240
        s = oracle.cell_means(y.astype(np.int64), 5)
        _, b = self.engine.run(scenes.pack(y), 3)
        flat = oracle.blur(s, oracle.FLAT, 5, oracle.frame_zoom(4896, 256))
        edge = oracle.blur(s, oracle.EDGE, 5, oracle.frame_zoom(4896, 256))
        near = np.r_[73:76, 77:80]                  # beside the step, where the levels differ
        self.assertTrue(np.all(abs(b[:, near] - edge[:, near]) < abs(flat[:, near] - edge[:, near])))

    def test_strength_is_monotonic_and_a_setting_mirrors_its_negation(self):
        scene = scenes.blobs(258, 300)
        outputs = {v: self.engine.run(scene, v)[0][:, :, :2].astype(int) for v in range(-5, 6)}
        base = scene[:, :, :2].astype(int)
        for sign in (1, -1):
            # Each side moves one way as the strength grows (the clip at 0 and 255 differs between the sides).
            direction = np.sign(outputs[5 * sign] - outputs[0])
            for v in range(0, 5):
                step = outputs[sign * (v + 1)] - outputs[sign * v]
                self.assertTrue(np.all(step * direction >= 0), sign * v)
                self.assertTrue(np.all(step[direction == 0] == 0), sign * v)
            self.assertTrue(np.any(direction > 0) and np.any(direction < 0))
        for v in range(1, 6):
            # Without clamping, +v and -v correct by exactly opposite amounts.
            plus, minus = outputs[v] - base, outputs[-v] - base
            free = (outputs[v] > 0) & (outputs[v] < 255) & (outputs[-v] > 0) & (outputs[-v] < 255)
            self.assertTrue(np.array_equal(plus[free], -minus[free]), v)
        energy = [abs(outputs[v] - base).sum() for v in range(0, 6)]
        self.assertEqual(energy, sorted(energy))
        self.assertLess(energy[0] + 1, energy[5])

    def test_positive_strength_adds_local_contrast_and_negative_removes_it(self):
        yy, xx = np.mgrid[0:300, 0:4896]       # the levels scale with the width: a full-width plane
        y = np.where((xx // 100 + yy // 100) % 2 == 0, 100, 150).astype(np.uint8)    # broad checkerboard
        scene = scenes.pack(y)
        dark, light = (slice(120, 180), slice(120, 180)), (slice(120, 180), slice(220, 280))
        for value, sign in ((5, 1), (-5, -1)):
            out, _ = self.engine.run(scene, value)
            delta = oracle.luma(out) - y.astype(int)
            self.assertLess(sign*delta[dark].mean(), 0, 'dark areas among light ones deepen (soften when negative)')
            self.assertGreater(sign*delta[light].mean(), 0, 'light areas among dark ones brighten (soften when negative)')

    def test_refusals(self):
        e = self.engine
        raster = np.zeros(64, np.uint8)
        pointer = raster.ctypes.data_as(host.ct.POINTER(host.ct.c_ubyte))
        for width, height, stride in ((3, 4, 16), (4, 4, 4), (4898, 4, 9900), (4, 3266, 16), (4, 0, 16)):
            self.assertEqual(e.dll.x70_clarity_analyze(pointer, width, height, stride, host.ct.byref(e.shot),
                                                       host.ct.byref(e.scratch)), -22)


if __name__ == '__main__':
    unittest.main()
