"""lib/tone-effects on the host: OFF is nothing, each effect's shape and
direction, black and white kept, and the same bytes for any row split."""
import unittest

import numpy as np

from decomp.mods.lib.tone_effects.tests.tone_host import Engine, pack, unpack  # noqa: E402

GRAY = 128


class ToneFx(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.engine = Engine()

    @classmethod
    def tearDownClass(cls):
        cls.engine.close()

    def apply(self, settings, words, **kw):
        ok, tables = self.engine.prepare(settings, **kw)
        self.assertEqual(ok, 1)
        return self.engine.pairs(tables, np.array(words, dtype=np.uint32))

    def test_off_is_nothing(self):
        self.assertEqual(self.engine.prepare({})[0], 0)
        # WC / MG alone do nothing to a color film.
        self.assertEqual(self.engine.prepare(dict(wc=5, mg=-3))[0], 0)
        self.assertEqual(self.engine.prepare(dict(wc=5, mg=-3), mono=True)[0], 1)
        # Out-of-range settings are refused, not clamped.
        self.assertEqual(self.engine.prepare(dict(vignette=4))[0], 0)
        self.assertEqual(self.engine.prepare(dict(wc=10), mono=True)[0], 0)

    def test_rolloff_is_a_shoulder(self):
        for grade, knee in ((1, 160), (2, 128)):
            ok, t = self.engine.prepare(dict(rolloff=grade))
            luma = list(t.luma)
            self.assertEqual(luma[:knee + 1], list(range(knee + 1)), 'identity below the knee')
            self.assertEqual(luma[255], 255, 'white stays white')
            self.assertTrue(all(b >= a for a, b in zip(luma, luma[1:])), 'monotone')
            self.assertLess(luma[255] - luma[245], 10 - grade * 2, 'flatter into white')
            # Chroma fades toward neutral near white only.
            scale = [c & 0x1ff for c in t.chroma]
            self.assertEqual(scale[192], 256)
            self.assertLess(scale[255], 160)

    def test_rolloff_keeps_neutral_neutral(self):
        out = self.apply(dict(rolloff=2), [pack(200, 200, 128, 128), pack(0, 0, 128, 128), pack(255, 255, 128, 128)])
        y0, y1, cb, cr = unpack(out)
        self.assertEqual((list(cb), list(cr)), ([128] * 3, [128] * 3))
        self.assertEqual((y0[1], y0[2]), (0, 255))
        self.assertGreater(y0[0], 200)

    def test_monochromatic_color_directions(self):
        def tint(wc, mg):
            _, _, cb, cr = unpack(self.apply(dict(wc=wc, mg=mg), [pack(GRAY, GRAY, 128, 128)], mono=True))
            return int(cb[0]) - 128, int(cr[0]) - 128
        cb, cr = tint(9, 0)
        self.assertTrue(cb < -6 and cr > 6, ('WC+ is warm', cb, cr))
        cb, cr = tint(-9, 0)
        self.assertTrue(cb > 6 and cr < -6, ('WC- is cool', cb, cr))
        # Fuji's sign: MG + is green, MG - is magenta (MakerNote 0x104b).
        cb, cr = tint(0, 9)
        self.assertTrue(cb < -6 and cr < -6, ('MG+ is green', cb, cr))
        cb, cr = tint(0, -9)
        self.assertTrue(cb > 6 and cr > 6, ('MG- is magenta', cb, cr))
        a, b = tint(3, 0), tint(6, 0)
        self.assertLess(abs(a[0]), abs(b[0]), 'steps grow')
        # Black and white stay neutral.
        out = self.apply(dict(wc=9, mg=9), [pack(0, 0, 128, 128), pack(255, 255, 128, 128)], mono=True)
        self.assertEqual(list(unpack(out)[2]), [128, 128])

    def test_split_toning(self):
        settings = dict(shadow=2, shadow_hue=4, highlight=2, highlight_hue=1)    # CYAN shadows, ORANGE highlights
        out = self.apply(settings, [pack(40, 40, 128, 128), pack(215, 215, 128, 128), pack(128, 128, 128, 128)])
        _, _, cb, cr = unpack(out)
        cb, cr = cb.astype(int) - 128, cr.astype(int) - 128
        self.assertTrue(cb[0] > 2 and cr[0] < -5, ('cyan shadows', cb[0], cr[0]))
        self.assertTrue(cb[1] < -4 and cr[1] > 4, ('orange highlights', cb[1], cr[1]))
        self.assertLess(abs(cb[2]) + abs(cr[2]), abs(cb[0]) + abs(cr[0]), 'midtones least')
        # BALANCE + gives the highlights more of the range.
        more = self.apply(dict(settings, balance=2), [pack(128, 128, 128, 128)])
        self.assertLess(int(unpack(more)[2][0]) - 128, cb[2])

    def test_vignette_corners(self):
        height, width = 640, 960     # a block of the gain (32 pixels) is small against the frame
        plane = np.full((height, width // 2), pack(200, 200, 160, 100), dtype=np.uint32)
        drops = []
        for grade, ev in ((1, 1 / 3), (2, 2 / 3), (3, 1.0)):
            ok, t = self.engine.prepare(dict(vignette=grade), width=width, height=height)
            out = self.engine.rows(t, plane.copy())
            y0 = (out & 255).astype(int)
            corner, center = y0[0, 0], y0[height // 2, width // 4]
            self.assertGreaterEqual(center, 199)
            expected = 200 * 2 ** (-ev / 2.2)
            self.assertLess(abs(corner - expected), 2.5, (grade, corner, expected))
            row = y0[height // 2]
            self.assertTrue(all(b >= a for a, b in zip(row[:width // 4], row[1:width // 4 + 1])), 'smooth, monotone')
            drops.append(center - corner)
        self.assertEqual(drops, sorted(drops))
        # Stopped down, less.
        ok, t = self.engine.prepare(dict(vignette=3), f_number=800, width=width, height=height)
        corner = int(self.engine.rows(t, plane.copy())[0, 0] & 255)
        self.assertGreater(corner, 200 * 2 ** (-1 / 2.2) + 10)

    def test_any_row_split_same_bytes(self):
        rng = np.random.default_rng(7)
        height, width = 40, 64
        plane = rng.integers(0, 2 ** 32, size=(height, width // 2), dtype=np.uint64).astype(np.uint32)
        settings = dict(vignette=2, rolloff=1, shadow=1, shadow_hue=5, highlight=2, highlight_hue=2, wc=3, mg=-2)
        ok, t = self.engine.prepare(settings, mono=True, width=width, height=height)
        whole = self.engine.rows(t, plane.copy())
        parts = plane.copy()
        for start, stop in ((0, 7), (7, 8), (8, 40)):
            parts[start:stop] = self.engine.rows(t, parts[start:stop].copy(), first_row=start)
        self.assertTrue(np.array_equal(whole, parts))
        # Without the vignette, rows and pairs agree.
        ok, t = self.engine.prepare(dict(settings, vignette=0), mono=True)
        self.assertTrue(np.array_equal(self.engine.rows(t, plane.copy()),
                                       self.engine.pairs(t, plane.reshape(-1).copy()).reshape(plane.shape)))


if __name__ == '__main__':
    unittest.main()
