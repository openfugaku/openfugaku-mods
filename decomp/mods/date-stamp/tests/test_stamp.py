"""Host tests of the date stamp renderer: formats, geometry for every frame
the camera produces, the corner choice, confinement to the stamp's box, and
golden images of the rendered digits. The firmware build links the same
stamp.c. Set DATE_STAMP_UPDATE_GOLDEN=1 to rewrite the goldens."""
from pathlib import Path
from ctypes import byref
import os
import unittest

import numpy as np
from PIL import Image

from decomp.mods.date_stamp.tests import stamp_model as model

GOLDEN = Path(__file__).resolve().parent/'golden'
# Every plane the encoder reads: 3:2 and 16:9 and 1:1 and the added
# crops, M and S scales.
PLANES = ((4896, 3264), (4896, 2760), (3264, 3264), (4896, 1728), (4896, 1808), (4896, 2448), (4896, 4080 - 816),
          (3456, 2304), (2496, 1664), (2176, 1632))


def luma(plane):
    return plane[:, 0::4].astype(int), plane[:, 1::4].astype(int)


class TextTests(unittest.TestCase):
    def test_formats(self):
        self.assertEqual(model.text('YMD'), "'25 11 06")
        self.assertEqual(model.text('DMY'), "06 11 '25")
        self.assertEqual(model.text('MDY'), "11 06 '25")
        self.assertEqual(model.text('TIME', hour=7, minute=5), '07:05')
        self.assertEqual(model.text('YMD', year=0, month=1, day=1), "'00 01 01")

    def test_an_invalid_clock_has_no_text(self):
        for fields in (dict(month=0), dict(month=13), dict(day=0), dict(day=32), dict(year=100), dict(hour=24),
                       dict(minute=60)):
            self.assertEqual(model.text('YMD', **fields), '', fields)


class GeometryTests(unittest.TestCase):
    def render(self, width, height, corner='RIGHT', style='ORANGE LED', fmt='YMD', background=60):
        plane = model.flat_plane(width, height, background)
        before = plane.copy()
        status, box = model.draw(plane, model.text(fmt), style, corner)
        self.assertEqual(status, 0, (width, height))
        return before, plane, box

    def test_every_frame_gets_a_stamp_three_percent_tall_inside_its_corner(self):
        for width, height in PLANES:
            for corner in model.CORNERS:
                with self.subTest(width=width, height=height, corner=corner):
                    before, plane, box = self.render(width, height, corner)
                    x, y, w, h = box
                    digits = height * 3 // 100
                    margin = digits + digits // 4
                    self.assertGreaterEqual(x, 0)
                    self.assertLessEqual(x + w, width)
                    self.assertLessEqual(y + h, height)
                    # Digits end one margin above the bottom edge, plus the halo.
                    halo = max(2, digits // 14)
                    self.assertEqual(y + h, height - margin + halo)
                    if corner == 'RIGHT':
                        self.assertEqual(x + w, width - margin + halo)
                    else:
                        self.assertEqual(x, margin - halo)
                    # Core pixels span the digit height (anti-aliasing adds a pixel).
                    changed = np.abs(luma(plane)[0] - luma(before)[0]) > 50
                    rows = np.nonzero(changed.any(axis=1))[0]
                    self.assertIn(rows.max() - rows.min() + 1, range(digits - 1, digits + 3))

    def test_only_the_stamp_box_changes(self):
        for width, height in PLANES[:5]:
            for style in model.STYLES:
                with self.subTest(width=width, height=height, style=style):
                    before, plane, (x, y, w, h) = self.render(width, height, style=style)
                    outside = plane.copy()
                    outside[y:y + h, x * 2:(x + w + 1) * 2] = before[y:y + h, x * 2:(x + w + 1) * 2]
                    np.testing.assert_array_equal(outside, before)

    def test_corner_choice_mirrors_the_stamp(self):
        _, right, box_right = self.render(4896, 3264, 'RIGHT')
        _, left, box_left = self.render(4896, 3264, 'LEFT')
        self.assertEqual(box_right[2:], box_left[2:])
        self.assertEqual(box_right[1], box_left[1])
        self.assertLess(box_left[0], 2448)
        self.assertGreater(box_right[0], 2448)

    def test_a_frame_too_small_is_refused_untouched(self):
        plane = model.flat_plane(64, 48)
        before = plane.copy()
        status, _ = model.draw(plane, model.text('YMD'))
        self.assertEqual(status, -22)
        np.testing.assert_array_equal(plane, before)

    def test_unsupported_text_is_refused(self):
        plane = model.flat_plane(4896, 3264)
        before = plane.copy()
        self.assertEqual(model.draw(plane, 'AB')[0], -22)
        self.assertEqual(model.draw(plane, '1' * 13)[0], -22)
        np.testing.assert_array_equal(plane, before)

    def test_styles_have_their_own_color(self):
        means = {}
        for style in model.STYLES:
            _, plane, (x, y, w, h) = self.render(4896, 3264, style=style)
            rgb = model.to_rgb(plane)[y:y + h, x:x + w].reshape(-1, 3).astype(int)
            bright = rgb[rgb.sum(axis=1) > 330]
            means[style] = bright.mean(axis=0)
        orange, white, yellow = means['ORANGE LED'], means['WHITE'], means['YELLOW']
        self.assertTrue(orange[0] > 230 and 90 < orange[1] < 170 and orange[2] < 60, orange)
        self.assertTrue(min(white) > 230, white)
        self.assertTrue(yellow[0] > 230 and yellow[1] > 190 and yellow[2] < 90, yellow)

    def test_the_led_style_glows_and_the_others_do_not(self):
        before, plane, (x, y, w, h) = self.render(4896, 3264, style='ORANGE LED', background=40)
        _, flat, _ = self.render(4896, 3264, style='WHITE', background=40)
        # Glow: pixels outside every digit that moved toward orange (Cr up) yet stay dark.
        cr_led = plane[:, 3::4].astype(int) - 128
        cr_white = flat[:, 3::4].astype(int) - 128
        halo = (cr_led > 3) & (cr_led < 60)
        self.assertGreater(halo.sum(), 500)
        self.assertEqual(((cr_white > 3) & (cr_white < 60)).sum(), 0, 'white has no halo')

    def test_chroma_is_shared_by_each_pair(self):
        rng = np.random.default_rng(3)
        width, height = 4896, 3264
        y = rng.integers(16, 240, (height, width), dtype=np.uint8)
        cb = rng.integers(60, 200, (height, width // 2), dtype=np.uint8)
        cr = rng.integers(60, 200, (height, width // 2), dtype=np.uint8)
        plane = model.from_ycc(y, cb, cr)
        before = plane.copy()
        status, (bx, by, bw, bh) = model.draw(plane, model.text('MDY'), 'YELLOW', 'LEFT')
        self.assertEqual(status, 0)
        self.assertGreater(np.abs(plane.astype(int) - before).sum(), 0)
        outside = plane.copy()
        outside[by:by + bh, bx * 2:(bx + bw + 1) * 2] = before[by:by + bh, bx * 2:(bx + bw + 1) * 2]
        np.testing.assert_array_equal(outside, before)


class GoldenTests(unittest.TestCase):
    """Rendered digits over a two-tone background, cropped to the stamp's box."""
    CASES = (
        ('orange-ymd-right', 'ORANGE LED', 'YMD', 'RIGHT', 40),
        ('white-dmy-right', 'WHITE', 'DMY', 'RIGHT', 70),
        ('yellow-mdy-left', 'YELLOW', 'MDY', 'LEFT', 70),
        ('orange-time-left', 'ORANGE LED', 'TIME', 'LEFT', 160),
    )

    def test_goldens(self):
        update = os.environ.get('DATE_STAMP_UPDATE_GOLDEN') == '1'
        for name, style, fmt, corner, background in self.CASES:
            with self.subTest(name):
                plane = model.flat_plane(4896, 3264, background, 118, 138)
                _, (x, y, w, h) = model.draw(plane, model.text(fmt, 25, 12, 31, 18, 5), style, corner)
                crop = model.to_rgb(plane)[y:y + h, x:x + w]
                path = GOLDEN/f'{name}.png'
                if update:
                    GOLDEN.mkdir(exist_ok=True)
                    Image.fromarray(crop).save(path, optimize=True)
                with Image.open(path) as image:
                    np.testing.assert_array_equal(np.asarray(image.convert('RGB')), crop)


class NegativeInk(unittest.TestCase):
    """stamp_draw_on a color negative (DATE STAMP with FILM BORDERS > NEGATIVE)."""

    def test_the_pass_never_reads_the_negative_s_tables(self):
        """They are in memory only while NEGATIVE's own pass runs, and the stamp's pass runs after it."""
        mod = Path(__file__).resolve().parents[1]
        for source in sorted(mod.rglob('*.[chS]')):
            if 'tests' not in source.parts:
                self.assertNotIn('x70_negative_', source.read_text(), source.relative_to(mod))

    def test_bounded_draw_matches_full_draw_from_the_first_saved_row(self):
        renderer = model.library()
        for fmt in model.FORMATS:
            for style in model.STYLES:
                for corner in model.CORNERS:
                    text = model.text(fmt).encode()
                    full = model.flat_plane(640, 432)
                    banded = full.copy()
                    pitch = full.shape[1]
                    whole = model.Target(full.ctypes.data, pitch, 640, 432, 12, 18, 8)
                    full_box, band_box = model.Box(), model.Box()
                    styles = model.STYLES.index(style), model.CORNERS.index(corner)
                    self.assertEqual(renderer.stamp_draw_on(byref(whole), text, *styles, 1, byref(full_box)), 0)
                    first = full_box.y
                    window = model.Target(banded.ctypes.data + first * pitch,
                                          pitch, 640, 432, 12, 18, 8)
                    for unit in range(256):
                        status = renderer.stamp_draw_unit(byref(window), first, text, *styles, 1,
                                                          unit, byref(band_box))
                        if status != 1:
                            break
                    self.assertEqual(status, 0)
                    self.assertEqual(bytes(full_box), bytes(band_box))
                    np.testing.assert_array_equal(full, banded)

    def test_negative_ink_lands_where_the_ink_was(self):
        """The box is the same, and nothing outside it changes. The colors: negative_ink_test.c."""
        for style in model.STYLES:
            plain, negative = model.flat_plane(1632, 1088), model.flat_plane(1632, 1088)
            _, box = model.draw(plain, "'25 11 06", style)
            _, negative_box = model.draw(negative, "'25 11 06", style, negative=True)
            self.assertEqual(box, negative_box)
            x, y, w, h = box
            outside = np.ones(plain.shape, bool)
            outside[y:y + h, (x & ~1) * 2:(x + w + 2) * 2] = False
            np.testing.assert_array_equal(negative[outside], model.flat_plane(1632, 1088)[outside], style)


if __name__ == '__main__':
    unittest.main()
