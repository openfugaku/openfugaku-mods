"""The glow keeps its size in a picture scaled up after it (x70_halo_zoom_scale), on the host engine.

The X70's digital teleconverter with upscaling on keeps a centered 3920 x 2612 (35 mm) or 2744 x 1828 (50 mm)
window of the 4896 x 3264 plane and scales it up to 4896 x 3264 after the glow. The halation mod draws that glow
with 16 or 12 pixel cells and x70_halo_zoom_scale's radii. A clipped lamp shrunk by the crop, so every focal length
saves the same picture, must glow as wide as at 28 mm: the glow's mean distance beyond the lamp's edge, weighted by
the light it adds (halation/walkthroughs/zoom.py measures the same on the emulator's JPEG)."""
import dataclasses
import unittest

import numpy as np
from PIL import Image

from decomp.mods.lib.halation.tests import halation_host
from decomp.mods.lib.halation.tests.halation_scenes import pack

WIDTH, HEIGHT = 4896, 3264
LAMP = 24
DARK = 22
# focal length: (window, zoom Q12, cell), as the halation mod's cell_size picks them.
FOCAL = {'35mm': ((3920, 2612), 3279, 16), '50mm': ((2744, 1828), 2295, 12)}
TOLERANCE = 0.05


def spread(on, off):
    lit = off >= 250
    yy, xx = np.nonzero(lit)
    edge = float(np.sqrt(lit.sum()/np.pi))
    rr = np.hypot(*np.mgrid[:off.shape[0], :off.shape[1]]-np.array([yy.mean(), xx.mean()])[:, None, None])
    ring = (rr > edge+3) & (rr < edge+900)
    glow = np.maximum(on[ring]-off[ring], 0)
    return float((glow*(rr[ring]-edge)).sum()/glow.sum())


def luma(packed):
    return packed[:, :, :2].reshape(packed.shape[0], -1)


class ZoomTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dll = halation_host.build(half=0)
        cls.engine = halation_host.Engine(cls.dll)
        yy, xx = np.mgrid[0:HEIGHT, 0:WIDTH]
        cls.distance = np.hypot(yy-HEIGHT//2, xx-WIDTH//2)

    def measure(self, config, window, cell, scale):
        y = np.full((HEIGHT, WIDTH), DARK, np.uint8)
        y[self.distance <= LAMP*window[0]/WIDTH] = 255
        packed = pack(y, np.full_like(y, 128), np.full_like(y, 128))
        out, _ = self.engine.run(packed, dataclasses.replace(config, reduction=cell, scale=scale))
        w, h = window
        x0, y0 = (WIDTH-w)//2, (HEIGHT-h)//2

        def saved(plane):
            crop = Image.fromarray(plane[y0:y0+h, x0:x0+w])
            return np.asarray(crop.resize((WIDTH, HEIGHT), Image.BILINEAR), float)
        return spread(saved(luma(out)), saved(luma(packed)))

    def test_unzoomed_scale_is_the_engine(self):
        for spread_q8 in (0, 80, 144, 256):
            self.assertEqual(self.dll.x70_halo_zoom_scale(4096, 16, 16, spread_q8), 256)

    def test_glow_keeps_its_size_in_the_saved_picture(self):
        for size in (0, 1, 2):
            config = self.engine.setting(3, 0, size, WIDTH)
            base = self.measure(config, (WIDTH, HEIGHT), 16, 256)
            for focal, (window, zoom, cell) in FOCAL.items():
                scale = self.dll.x70_halo_zoom_scale(zoom, 16, cell, config.spread)
                ratio = self.measure(config, window, cell, scale)/base
                with self.subTest(size=size, focal=focal, scale=scale):
                    self.assertLess(abs(ratio-1), TOLERANCE, ratio)


if __name__ == '__main__':
    unittest.main()
