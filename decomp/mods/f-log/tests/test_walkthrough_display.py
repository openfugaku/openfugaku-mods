"""Regression: hero-camera-meter-01 passed while its LCD video was black."""
from io import BytesIO
import unittest

import numpy as np
from PIL import Image, ImageDraw

from decomp.mods.f_log.walkthroughs.lcd import scene


def png(image):
    out = BytesIO()
    image.save(out, format='PNG')
    return out.getvalue()


class VisibleLCD(unittest.TestCase):
    def test_black_osd_with_af_box_cannot_prove_the_scene(self):
        image = Image.new('RGB', (720, 480))
        draw = ImageDraw.Draw(image)
        draw.rectangle((324, 204, 396, 276), outline='white', width=2)
        draw.text((50, 440), 'F2.8 ISO200', fill='white')
        with self.assertRaisesRegex(AssertionError, 'black'): scene(png(image))

    def test_flat_bright_plane_cannot_prove_the_scene(self):
        with self.assertRaisesRegex(AssertionError, 'flat'):
            scene(png(Image.new('RGB', (720, 480), (90, 90, 90))))

    def test_dark_foreground_and_varying_sky_are_valid(self):
        image = np.zeros((480, 720, 3), dtype=np.uint8)
        ramp = np.arange(720, dtype=np.uint16) % 128 + 40
        image[:240, :, :] = np.stack([ramp, ramp+20, ramp+40], axis=-1)
        _, metrics = scene(png(Image.fromarray(image)))
        self.assertGreater(metrics['lit_fraction'], .2)
        self.assertGreater(metrics['spatial_std'], 8)

    def test_log_look_requires_lifted_shadows_and_compressed_contrast(self):
        from decomp.mods.f_log.walkthroughs.lcd import log_look
        stock = np.broadcast_to(np.linspace(0, 200, 72)[None, :, None], (48, 72, 3)).copy()
        with self.assertRaisesRegex(AssertionError, 'compress'):
            log_look(stock, stock + 40)
        with self.assertRaisesRegex(AssertionError, 'lift'):
            log_look(stock, stock * .8)
        metrics = log_look(stock, 40 + stock * .7)
        self.assertGreater(metrics['log_shadow'], metrics['stock_shadow'])
        self.assertLess(metrics['log_span'], metrics['stock_span'])


if __name__ == '__main__': unittest.main()
