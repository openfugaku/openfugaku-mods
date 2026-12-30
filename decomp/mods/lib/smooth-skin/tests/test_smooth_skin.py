"""lib/smooth-skin: compiled C against the numpy model, plus the properties
the header promises. No emulator, camera or ARM."""
import unittest

import numpy as np

from decomp.mods.lib.smooth_skin.tests import smooth_skin_host as host
from decomp.mods.lib.smooth_skin.tests import smooth_skin_model as model

SIZES = ((2, 1), (2, 3), (6, 9), (10, 11), (34, 17), (130, 40), (258, 61), (4896, 12))
LEVELS = {'WEAK': 1, 'STRONG': 2}


def scene(width, height, seed=0, noise=25):
    rng = np.random.default_rng(seed + width*7 + height)
    y = np.clip(128 + 40*np.sin(np.arange(width)/9)[None, :] + rng.normal(0, noise, (height, width)), 0, 255)
    packed = np.empty((height, width//2, 4), np.uint8)
    packed[:, :, :2] = y.astype(np.uint8).reshape(height, -1, 2)
    packed[:, :, 2:] = rng.integers(0, 256, (height, width//2, 2))
    return packed


def fine_energy(packed):
    y = packed[:, :, :2].reshape(packed.shape[0], -1).astype(float)
    return np.var(y - model.box_q4(y.astype(np.uint8), 2)/16)


class SmoothSkinTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dll = host.build()

    def test_tables_are_the_fitted_law(self):
        self.assertTrue(np.array_equal(host.gains(self.dll), np.stack([model.gates(level) for level in LEVELS])))

    def test_c_equals_the_model(self):
        for width, height in SIZES:
            for noise in (3, 25, 90):
                packed = scene(width, height, noise=noise)
                for name, level in LEVELS.items():
                    status, out = host.apply(self.dll, packed, level, padding=8)
                    self.assertEqual(status, 0)
                    self.assertTrue(np.array_equal(out, model.apply_packed(packed, name)), (width, height, noise, name))

    def test_a_wider_build_takes_the_widest_x_processor_4_picture(self):
        wide = host.build(6240)
        packed = scene(6240, 26, noise=4)
        for name, level in LEVELS.items():
            status, out = host.apply(wide, packed, level)
            self.assertEqual(status, 0)
            self.assertTrue(np.array_equal(out, model.apply_packed(packed, name)), name)
            self.assertEqual(host.apply(wide, scene(6242, 4), level)[0], -22)
            self.assertEqual(host.apply(self.dll, packed, level)[0], -22)

    def test_any_split_gives_the_bytes_of_one_band(self):
        for width, height, splits in ((34, 17, (1, 5, 13, 16)), (258, 61, (1, 12, 30, 48, 60)), (4896, 40, (20,))):
            packed = scene(width, height, noise=25)
            for name, level in LEVELS.items():
                whole = host.apply(self.dll, packed, level)[1]
                for split in splits:
                    self.assertTrue(np.array_equal(host.apply_split(self.dll, packed, level, split), whole),
                                    (width, height, split, name))

    def test_flat_fields_and_chroma_are_unchanged(self):
        packed = scene(130, 40)
        flat = packed.copy()
        flat[:, :, :2] = 77
        self.assertTrue(np.array_equal(host.apply(self.dll, flat, LEVELS['STRONG'])[1], flat))
        out = host.apply(self.dll, packed, LEVELS['STRONG'])[1]
        self.assertTrue(np.array_equal(out[:, :, 2:], packed[:, :, 2:]))

    def test_faint_texture_is_damped_and_strong_edges_are_kept(self):
        faint = scene(258, 60, noise=3)
        off = fine_energy(faint)
        weak, strong = (fine_energy(host.apply(self.dll, faint, level)[1]) for level in LEVELS.values())
        self.assertLess(strong, weak)
        self.assertLess(weak, off)
        edges = faint.copy()
        edges[:, :, :2] = np.where((np.arange(258)//8 % 2).reshape(1, -1, 2), 255, 0)
        self.assertTrue(np.array_equal(host.apply(self.dll, edges, LEVELS['STRONG'])[1], edges))

    def test_off_unknown_levels_and_bad_geometry_are_refused(self):
        packed = scene(10, 4)
        pointer = packed.ctypes.data_as(host.ct.POINTER(host.ct.c_ubyte))
        for level in (0, 3, -1):
            self.assertEqual(self.dll.x70_smooth_skin_apply(pointer, 10, 4, 20, level, host.ct.byref(host.Scratch())),
                             -22, level)
        for width, height, stride in ((0, 4, 40), (9, 4, 40), (4898, 4, 9796), (10, 0, 40), (10, 4, 19)):
            status = self.dll.x70_smooth_skin_apply(pointer, width, height, stride, 2, host.ct.byref(host.Scratch()))
            self.assertEqual(status, -22, (width, height, stride))


if __name__ == '__main__':
    unittest.main()
