"""lib/film-negative: generated tables, the host-compiled C against the
fixed-point model, the film's look (orange base, headroom, density curve) and
the round trip through a JPEG and a standard inversion."""
import importlib.util
from pathlib import Path
import unittest

import numpy as np

HERE = Path(__file__).resolve().parent
from decomp.mods.lib.film_negative.tests import film_negative_host  # noqa: E402
from decomp.mods.lib.film_negative import model  # noqa: E402
from decomp.mods.lib.film_negative.tests import roundtrip  # noqa: E402
from decomp.mods.lib.film_negative.tests import film_negative_scenes  # noqa: E402

generator_spec = importlib.util.spec_from_file_location('film_negative_generate', HERE.parent / 'generate.py')
generate = importlib.util.module_from_spec(generator_spec)
generator_spec.loader.exec_module(generate)

BLACK, WHITE = model.word((0, 0, 0)), model.word((255, 255, 255))


class Tables(unittest.TestCase):
    def test_generated_tables_are_current(self):
        self.assertEqual(generate.PACKED.read_text(), generate.render_packed(), 'run generate.py')
        self.assertEqual(generate.OUT.read_text(), generate.render(), 'run generate.py')

    def test_scan_codes_fall_and_keep_headroom(self):
        n = model.scan_codes()
        self.assertTrue(np.all(np.diff(n, axis=1) < 0), 'a brighter positive is a denser negative')
        self.assertTrue(np.all(np.diff(n, axis=1)[:, 32:] < -1/16), 'midtones and highlights stay apart')
        self.assertLess(n.max(), model.SCAN_MAX, 'the clear base never reaches the cap')
        # The base (positive black) stays at or below 240, the densest
        # channel (blue at a positive white) above 20.
        self.assertTrue(np.all(n[:, 0] <= 240.5), n[:, 0])
        self.assertTrue(np.all(n[:, -1] >= 20), n[:, -1])

    def test_table_rows_clamp_and_fields_fit(self):
        t = model.tables().astype(np.int64)
        inside = t[:, model.LUT_OFFSET:model.LUT_OFFSET+256]
        self.assertTrue(np.all(t[:, :model.LUT_OFFSET] == inside[:, :1]), 'below black clamps to black')
        self.assertTrue(np.all(t[:, model.LUT_OFFSET+256:] == inside[:, -1:]), 'above white clamps to white')
        y, cb, cr = t[..., 0] >> 16, t[..., 0] & 0xffff, t[..., 1]
        self.assertLess(y.max(axis=1).sum(), 1 << 16, 'a pixel\'s Y shares fit 16 bits')
        self.assertLess(2*cb.max(axis=1).sum(), 1 << 16, 'a pair\'s Cb shares fit 16 bits')
        self.assertLess(2*cr.max(axis=1).sum(), 1 << 16, 'a pair\'s Cr shares fit 16 bits')
        # Every chroma offset of a pair stays inside the tables.
        codes = np.arange(256)
        for d in model.chroma_offsets(codes[:, None], codes[None, :]):
            self.assertGreaterEqual(int(d.min()), -model.LUT_OFFSET)
            self.assertLess(int(d.max())+255+model.LUT_OFFSET, model.LUT_SIZE)

    def test_fixed_point_matches_the_float_model(self):
        """Every gray and a set of colors: the packed path is the float model
        within the rounding of 8-bit output (half a code plus chroma)."""
        rgb = np.concatenate([np.repeat(np.arange(256)[:, None], 3, axis=1),
                              np.random.default_rng(1).integers(0, 256, (4096, 3))]).astype(np.float64)
        pixels = np.repeat(rgb[None], 2, axis=1).reshape(1, -1, 3)       # each color twice: one pair
        packed = model.pack(pixels)
        got = model.unpack(model.negate_packed(packed))[0, 0::2].astype(float)
        want = model.negative(model.unpack(packed)[0, 0::2]/255.)*255
        self.assertLess(np.abs(got-want)[:256].max(), 2.0, 'grays')
        self.assertLess(np.abs(got-want).mean(), 1.0)


class Look(unittest.TestCase):
    def test_orange_mask(self):
        r, g, b = model.word_rgb(model.negate_word(BLACK))
        self.assertGreater(r, g+30)
        self.assertGreater(g, b+30)
        self.assertTrue(225 <= r <= 245 and 170 <= g <= 200 and 125 <= b <= 160, (r, g, b))

    def test_density_is_straight_in_log_exposure_with_film_gamma(self):
        """Above the flare toe (positive codes 64..255), density against log10
        exposure is a straight line of slope gamma per channel."""
        p = np.arange(64, 256)/255.
        lin = model.decode(p)
        d = model.density(np.repeat(p[:, None], 3, axis=1))
        for c, gamma in enumerate(model.GAMMA):
            slope = np.polyfit(np.log10(lin+model.flare()), d[:, c], 1)[0]
            self.assertAlmostEqual(slope, gamma, places=6)
        self.assertTrue(np.all(np.abs(d[-1]-np.array(model.GAMMA)*model.PAPER_RANGE) < 1e-9))

    def test_the_negative_is_inverted_and_low_contrast(self):
        ramp = np.repeat(np.linspace(0, 255, 64)[None, :, None], 3, axis=2).repeat(2, axis=0).astype(np.uint8)
        neg = model.unpack(model.negate_packed(model.pack(ramp))).astype(int)
        luma = neg @ np.array([.299, .587, .114])
        self.assertTrue(np.all(np.diff(luma[0]) <= 0.5), 'brighter positive, darker negative')
        span = luma[0, 0]-luma[0, -1]
        self.assertTrue(120 <= span <= 170, ('a low-contrast negative spans about 60 % of the codes', span))


class Host(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dll = film_negative_host.build()

    def test_matches_the_model_bit_for_bit(self):
        rng = np.random.default_rng(3)
        packed = rng.integers(0, 256, (64, 256, 4), dtype=np.uint8)
        # Every Y with extreme and neutral chroma.
        grid = np.array([(y, y2, cb, cr) for y in range(0, 256, 5) for y2 in (0, 255, y)
                         for cb in (0, 1, 127, 128, 129, 255) for cr in (0, 128, 255)], np.uint8)
        packed[:grid.shape[0]//256] = grid[:grid.shape[0]//256*256].reshape(-1, 256, 4)
        got, _ = film_negative_host.negate(self.dll, packed)
        np.testing.assert_array_equal(got, model.negate_packed(packed))

    def test_words_and_row_padding(self):
        for value in (BLACK, WHITE, model.word((236, 158, 52)), 0x80807f10):
            self.assertEqual(self.dll.FM_Negative_word(self.dll.chroma, value), model.negate_word(value), hex(value))
        packed = film_negative_scenes.chart(64, 32)
        got, buffer = film_negative_host.negate(self.dll, model.pack(packed), padding=24, offset=16)
        rows = buffer[16:16+32*(64*2+24)].reshape(32, -1)
        self.assertTrue(np.all(rows[:, 128:] == 0xa7), 'the row padding is untouched')
        self.assertTrue(np.all(buffer[:16] == 0xa7) and np.all(buffer[16+32*(128+24):] == 0xa7))
        np.testing.assert_array_equal(got, model.negate_packed(model.pack(packed)))


class RoundTrip(unittest.TestCase):
    """The camera's negative JPEG, inverted by the standard scheme (model.invert),
    against the camera's normal positive JPEG, both JPEG quality 95, 4:2:2.

    Thresholds (CIEDE2000): under 1 is invisible, 2 is visible only side by
    side on close inspection. JPEG and 8-bit quantization of the
    low-contrast negative set a floor near 1 (the positive JPEG alone costs
    about 0.8); auto levels add a little. Real camera photos measure a mean
    of 1.0 to 1.7 (README.md)."""

    @classmethod
    def setUpClass(cls):
        cls.scene = film_negative_scenes.chart()
        cls.auto = roundtrip.run(cls.scene)

    def test_auto_levels_delta_e(self):
        self.assertLess(self.auto.mean, 2.5)
        self.assertLess(self.auto.p95, 6.0)

    def test_colorchecker_patches(self):
        """The 24 patches' centers: mean under 2.5, no patch over 5."""
        h, w, _ = self.scene.shape
        band, pw = h//8, w//6
        errors = [self.auto.delta_e[(i//6)*band+band//4:(i//6)*band+3*band//4, (i % 6)*pw+pw//4:(i % 6)*pw+3*pw//4].mean()
                  for i in range(24)]
        self.assertLess(np.mean(errors), 2.5, errors)
        self.assertLess(max(errors), 5.0, errors)

    def test_tone_curves_follow_the_positive(self):
        """Per channel, the mean inverted code of each 16-code bin of the
        positive is within 8 codes (3 %) of the bin's own mean."""
        curves, _ = self.auto.curves()
        reference, _ = model.tone_curves(self.auto.positive, self.auto.positive)
        diff = np.nan_to_num(curves-reference)
        self.assertLess(np.abs(diff).max(), 8.0, np.round(diff, 1))

    def test_gray_stays_gray(self):
        """The gray ramp inverts neutral: |a*|, |b*| under 2 on average."""
        h, w, _ = self.scene.shape
        band = h//8
        lab = model.lab(self.auto.inverted[4*band+8:5*band-8, 16:-16]/255.)
        self.assertLess(np.abs(lab[..., 1]).mean(), 2.0)
        self.assertLess(np.abs(lab[..., 2]).mean(), 2.0)

    def test_the_film_base_from_the_rebate_gives_the_same_picture(self):
        """Sampling the base on a rebate (positive black, as FILM BORDERS'
        35MM NEGATIVE frame draws it) instead of the brightest film."""
        base = model.decode(model.word_rgb(model.negate_word(BLACK))/255.)
        rebate = roundtrip.run(self.scene, base=base)
        self.assertLess(abs(rebate.mean-self.auto.mean), 0.3)

    def test_the_film_levels_measure_the_negative_alone(self):
        """With the film's own base and levels (what auto levels estimate),
        what remains is the negative's 8-bit and JPEG loss."""
        film = roundtrip.run(self.scene, base=model.film_base(), levels=model.film_levels())
        self.assertLess(film.mean, 1.6)
        self.assertLess(film.p95, 4.0)

    def test_host_c_round_trip(self):
        dll = film_negative_host.build()
        result = roundtrip.run(self.scene, negate=lambda p: film_negative_host.negate(dll, p)[0])
        self.assertAlmostEqual(result.mean, self.auto.mean, places=9)


if __name__ == '__main__':
    unittest.main()
