"""Tests for generate.transfer(): source-body film curves on this body's tone."""
import unittest

from decomp.mods.lib.films.generate import evaluate, gray_code, gray_lightness, transfer

SEGMENTS = [2, 2, 3, 4, 5, 5, 5, 6, 6]


def curve(f):
    """A monotonic nine-segment curve with Bezier points sampled from f."""
    points, start = [], 0.0
    for e in SEGMENTS:
        width = 2**e/256
        points += [round(16383*f(start+width*k/3)) for k in range(3)]
        start += width
    points.append(16383)
    return dict(segments=SEGMENTS, segment_exponents=SEGMENTS, points=points, points_u14=points)


SOURCE_PROVIA = curve(lambda x: x**.5)
TARGET_PROVIA = curve(lambda x: x**.6)
SOURCE_FILM = curve(lambda x: x**.45)
FLAT = ([0.0, 100.0], [0.0, 0.0])
NO_MAP = lambda y: y


def shadow(y):
    """The X100VI's map of a 14-bit curve output: the lower of a fall of 96/171 from 0 and a return of 1/8 to 171/512."""
    return y - 32*max(0.0, min(96*y/32/171, (171 - y/32)/8))


LIFTED = dict(SOURCE_PROVIA, points=[400] + SOURCE_PROVIA['points'][1:], points_u14=[400] + SOURCE_PROVIA['points'][1:])
TOE = ([0.0, 20.0, 40.0, 100.0], [-3.0, -1.0, 0.0, 0.0])


class Transfer(unittest.TestCase):
    def test_source_provia_lands_on_target_provia(self):
        port = transfer(SOURCE_PROVIA, TARGET_PROVIA, FLAT, NO_MAP)
        for j in range(0, 1025, 16):
            self.assertAlmostEqual(port(SOURCE_PROVIA, j/1024), evaluate(TARGET_PROVIA, j/1024), delta=0.5)

    def test_calibration_takes_the_body_tone_out(self):
        port = transfer(SOURCE_PROVIA, TARGET_PROVIA, TOE, NO_MAP)
        for j in range(16, 1025, 16):
            lightness = gray_lightness(evaluate(TARGET_PROVIA, j/1024))
            dl = -3 + lightness/10 if lightness < 20 else min(0.0, -1 + (lightness-20)/20)
            self.assertAlmostEqual(gray_lightness(port(SOURCE_PROVIA, j/1024)), lightness - dl, delta=0.01)

    def test_a_film_is_evaluated_at_the_source_input(self):
        port = transfer(SOURCE_PROVIA, TARGET_PROVIA, FLAT, NO_MAP)
        for j in range(16, 1025, 16):
            y, low, high = evaluate(TARGET_PROVIA, j/1024), 0.0, 1.0
            for _ in range(40):                  # SOURCE_PROVIA^-1(y)
                low, high = ((low+high)/2, high) if evaluate(SOURCE_PROVIA, (low+high)/2) < y else (low, (low+high)/2)
            x = (low+high)/2
            self.assertAlmostEqual(port(SOURCE_FILM, j/1024), evaluate(SOURCE_FILM, x), delta=2)

    def test_the_shadow_map_leaves_source_provia_on_target_provia(self):
        port = transfer(SOURCE_PROVIA, TARGET_PROVIA, FLAT, shadow)
        for j in range(0, 1025, 16):
            self.assertAlmostEqual(port(SOURCE_PROVIA, j/1024), evaluate(TARGET_PROVIA, j/1024), delta=0.5)

    def test_the_shadow_map_acts_on_the_film_curve_output(self):
        """shadow(film(source^-1(shadow^-1(source output)))): a film that starts above 0 renders darker there, and
        its shadows differ from the film curve read at the source input."""
        port, plain = transfer(SOURCE_PROVIA, TARGET_PROVIA, FLAT, shadow), transfer(SOURCE_PROVIA, TARGET_PROVIA, FLAT, NO_MAP)
        self.assertAlmostEqual(plain(LIFTED, 0.0), 400, delta=0.5)
        self.assertAlmostEqual(port(LIFTED, 0.0), 400*75/171, delta=0.5)
        self.assertGreater(max(abs(port(SOURCE_FILM, j/1024) - plain(SOURCE_FILM, j/1024)) for j in range(1, 64)), 30)
        for j in range(256, 1025, 16):                          # past the map's reach nothing moves
            self.assertAlmostEqual(port(SOURCE_FILM, j/1024), plain(SOURCE_FILM, j/1024), delta=0.5)

    def test_gray_code_inverts_gray_lightness(self):
        for code in range(0, 16384, 97):
            self.assertAlmostEqual(gray_code(gray_lightness(code)), code, delta=1e-6)



class StillLayout(unittest.TestCase):
    # The located still builder (scan_compute_base_coefficients) and the
    # measured chroma per sensor and processor choose each body's layout.
    LAYOUTS = {'x70-110': 'working', 'xe2s-111': 'working', 'xe2-411': 'working', 'xt10-131': 'working',
               'x100t-111': 'working', 'xt1-552': 'working', 'x30-103': 'srgb', 'x20-103': 'srgb',
               'xt20-211': 'srgb', 'x100f-212': 'srgb'}

    def test_layouts_follow_the_latch_and_the_calibration(self):
        from decomp.mods.lib.films.generate import still_layout
        self.assertEqual({body: still_layout(body) for body in self.LAYOUTS}, self.LAYOUTS)

    def test_a_working_layout_has_a_sensor_relation(self):
        from decomp.mods.lib.films import sensor_relation
        for firmware_id, layout in self.LAYOUTS.items():
            if layout == 'working':
                self.assertEqual(sensor_relation.sensor_relation('x100vi-131', firmware_id).shape, (3, 3), firmware_id)

    def test_latch_needs_the_located_builder(self):
        from decomp.mods.lib.films.generate import still_latch
        # X20 1.03 0x1079688 and X30 1.03 0x10d1108 start like X70 1.10
        # 0x10984b8 through cpy r4, r1; X-T20 locates no still builder.
        self.assertEqual([still_latch(body) for body in ('x20-103', 'x30-103', 'xt20-211')], [True, True, False])


class BodyChroma(unittest.TestCase):
    def test_the_x100vi_2x2_on_cr_cb_is_the_body_2x2_on_color_differences(self):
        """X100VI: (Cr', Cb') = K (Cr, Cb) / 1024 with Cr = 730 dr / 1024, Cb = 578 db / 1024 (0x3139988).
        This body: Cr' = (c0 dr + c1 db) 730 / 1024^2, Cb' = (c2 dr + c3 db) 578 / 1024^2."""
        from decomp.mods.lib.films.generate import body_chroma
        k = (747, 41, -298, 660)                          # CLASSIC Neg.
        self.assertEqual(body_chroma(k), [747, 32, -376, 660])
        c = body_chroma(k)
        for dr, db in ((100, 0), (0, 100), (60, -40), (-75, 90)):
            cr, cb = 730*dr/1024, 578*db/1024
            x100vi = ((k[0]*cr + k[1]*cb)/1024, (k[2]*cr + k[3]*cb)/1024)
            body = ((c[0]*dr + c[1]*db)*730/1024**2, (c[2]*dr + c[3]*db)*578/1024**2)
            for a, b in zip(x100vi, body):
                self.assertAlmostEqual(a, b, delta=0.1)


if __name__ == '__main__':
    unittest.main()
