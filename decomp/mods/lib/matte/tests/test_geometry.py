import ctypes as c
from pathlib import Path
import unittest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[5]
LIBRARY = Path(__file__).resolve().parents[1]


class Ratio(c.Structure):
    _fields_ = [('width', c.c_ushort), ('height', c.c_ushort)]


class Size(c.Structure):
    _fields_ = [('kind', c.c_uint), ('value', c.c_uint)]


class Limits(c.Structure):
    _fields_ = [('width_alignment', c.c_uint), ('height_alignment', c.c_uint),
                ('maximum_width', c.c_uint), ('maximum_height', c.c_uint),
                ('maximum_pixels', c.c_uint),
                ('maximum_bytes', c.c_uint)]


class Geometry(c.Structure):
    _fields_ = [(name, c.c_uint) for name in
                ('width height stride bytes left top right bottom '
                 'source_width source_height content_width content_height').split()]


class Color(c.Structure):
    _fields_ = [('red', c.c_ubyte), ('green', c.c_ubyte), ('blue', c.c_ubyte)]


class GeometryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        source = LIBRARY / 'geometry.c'
        object = HostObject(source.relative_to(ROOT), ('-fPIC', '-std=c99', '-Wall', '-Wextra', '-Werror'),
                            (LIBRARY / 'include', ROOT / 'decomp/mods/lib/color/include'))
        cls.lib = c.CDLL(str(HostBuilder(ROOT).build_library(HostLink('matte', (object,)))))
        cls.lib.matte_geometry_compute.argtypes = (c.c_uint, c.c_uint, Size,
                                                    c.POINTER(Ratio), c.c_uint,
                                                    c.POINTER(Limits), c.POINTER(Geometry))
        cls.lib.matte_packed_word.argtypes = (Color,)
        cls.lib.matte_packed_word.restype = c.c_uint
        cls.lib.matte_ratio_normalize.argtypes = (c.POINTER(Ratio),)

    def geometry(self, width=4896, height=3264, kind=1, value=5, ratio=None, limits=None,
                 fit=0):
        out = Geometry()
        ratio_ptr = c.pointer(ratio) if ratio else None
        limits = limits or Limits(16, 8, 16384, 16384, 20_736_000, 41_472_000)
        status = self.lib.matte_geometry_compute(width, height, Size(kind, value),
                                                  ratio_ptr, fit, c.byref(limits), c.byref(out))
        return status, out

    def test_percent_applies_to_each_dimension_and_aligns_outward(self):
        status, g = self.geometry(value=5)
        self.assertEqual(status, 0)
        self.assertEqual((g.width, g.height), (5392, 3760))
        self.assertEqual((g.left, g.right, g.top, g.bottom), (248, 248, 248, 248))
        self.assertEqual((g.content_width, g.content_height), (4896, 3264))
        self.assertGreaterEqual(g.left * 2 + 4896 - g.width, 0)
        self.assertGreaterEqual(g.top * 2 + 3264 - g.height, 0)

    def test_fixed_pixels_keep_a_minimum_on_every_side(self):
        for pixels in (16, 64, 128):
            status, g = self.geometry(kind=0, value=pixels)
            self.assertEqual(status, 0)
            self.assertGreaterEqual(min(g.left, g.top, g.right, g.bottom), pixels)
            self.assertEqual(g.stride, g.width * 2)
            self.assertEqual(g.bytes, g.stride * g.height)

    def test_aspect_ratio_creates_canvas_with_at_least_the_border(self):
        for ratio in (Ratio(16, 9), Ratio(1, 1), Ratio(239, 100)):
            status, g = self.geometry(ratio=ratio, fit=4896 * 3264)
            self.assertEqual(status, 0)
            self.assertGreaterEqual(min(g.left, g.top, g.right, g.bottom), 1)
            self.assertLessEqual(abs(g.width * ratio.height - g.height * ratio.width),
                                 max(g.width * ratio.height, g.height * ratio.width) // 100)
            self.assertLessEqual(g.width * g.height, 4896 * 3264)

    def test_portrait_ratio_and_zero_border_are_supported(self):
        status, g = self.geometry(width=2496, height=1664, ratio=Ratio(3, 4), value=0)
        self.assertEqual(status, 0)
        self.assertLess(g.width, g.height)

    def test_input_limits_and_overflow_refuse_before_returning_geometry(self):
        for width, height, limit in (
                (0, 3264, None),
                (4896, 3264, Limits(16, 8, 4895, 16384, 20_736_000, 41_472_000)),
                (4896, 3264, Limits(16, 8, 16384, 16384, 20_736_000, 1))):
            status, g = self.geometry(width=width, height=height, limits=limit)
            self.assertNotEqual(status, 0)
            self.assertEqual((g.width, g.height, g.bytes), (0, 0, 0))

    def test_panorama_envelope_refuses_ten_and_twenty_five_percent_without_fit(self):
        for percent in (10, 25):
            status, g = self.geometry(value=percent)
            self.assertNotEqual(status, 0)
            self.assertEqual((g.width, g.height), (0, 0))

    def test_shrink_to_fit_caps_the_canvas_at_the_shots_pixel_count(self):
        fit = 4896 * 3264
        for percent, proportion in ((10, 0.10), (25, 0.25)):
            status, g = self.geometry(value=percent, fit=fit)
            self.assertEqual(status, 0)
            self.assertLessEqual(g.width * g.height, fit)
            self.assertLess(g.content_width, 4896)
            self.assertEqual((g.content_width % 16, g.content_height % 8), (0, 0))
            self.assertEqual((g.left * 2 + g.top * g.stride) % 16, 0)
            self.assertAlmostEqual(g.left / g.content_width, proportion, delta=0.01)
            border = (4896 * percent + 99) // 100
            scaled = border * g.content_width / 4896
            self.assertLessEqual(abs(g.left - scaled), 16)
            self.assertLessEqual(abs(g.top - scaled), 16)

    def test_shrink_to_fit_keeps_the_output_ratio(self):
        status, g = self.geometry(value=25, ratio=Ratio(1, 1), fit=4896 * 3264)
        self.assertEqual(status, 0)
        self.assertLessEqual(g.width * g.height, 4896 * 3264)
        self.assertLessEqual(abs(g.width - g.height), 8)
        self.assertLess(g.content_width, 4896)

    def test_desqueezed_picture_in_a_ratio_matte_keeps_its_shape(self):
        # X-T1 5.52 M 3:2 (3456x2304). lib/shaped-capture widens it to
        # 4608x2304 for DESQUEEZE JPEG 1.33X before MATTE composes, and
        # SHRINK TO FIT counts those pixels. Camera, 2026-12-18: 5%, 3:2,
        # SHRINK ON saved 3456x2304 without desqueeze and 3984x2656 with it.
        stock, desqueezed = (3456, 2304), (4608, 2304)
        status, g = self.geometry(*stock, value=5, ratio=Ratio(3, 2), fit=3456 * 2304)
        self.assertEqual(status, 0)
        self.assertEqual((g.width, g.height, g.content_width, g.content_height),
                         (3456, 2304, 2992, 1992))
        status, g = self.geometry(*desqueezed, value=5, ratio=Ratio(3, 2), fit=4608 * 2304)
        self.assertEqual(status, 0)
        self.assertEqual((g.width, g.height), (3984, 2656))
        self.assertEqual((g.content_width, g.content_height), (3616, 1808))
        self.assertEqual((g.left, g.top), (184, 424))
        self.assertEqual(g.content_width, 2 * g.content_height)
        self.assertGreater(g.top, g.left)
        # Ratio OFF: equal borders around the desqueezed picture.
        status, g = self.geometry(*desqueezed, value=5, fit=4608 * 2304)
        self.assertEqual(status, 0)
        self.assertEqual((g.width, g.height, g.content_width, g.content_height),
                         (4400, 2400, 3984, 1992))
        self.assertLessEqual(abs(g.left - g.top), 8)

    def test_fit_never_goes_past_the_camera_proven_envelope(self):
        status, g = self.geometry(width=6512, height=3264, value=5, fit=6512 * 3264)
        self.assertEqual(status, 0)
        self.assertLessEqual(g.width * g.height, 9600 * 2160)
        self.assertLess(g.content_width, 6512)

    # lib/still-passes takes a plane of at most 4896 x 3264 at a 9888-byte
    # pitch on EXR II (the still_plane_max_* target fields). Its passes run
    # after compose, so they get the canvas's photograph inset
    # (FM_StillComposedAsked, answered by lib/picture-shape/exr2/canvas).
    PLANE_WIDTH, PLANE_HEIGHT, PLANE_PITCH = 4896, 3264, 9888
    BORDERS = ((0, 8), (0, 64), (0, 128), (1, 5), (1, 10), (1, 25))

    def test_shrink_to_fit_insets_fit_the_still_pass_plane(self):
        for kind, value in self.BORDERS:
            with self.subTest(kind=kind, value=value):
                status, g = self.geometry(kind=kind, value=value, fit=4896 * 3264)
                self.assertEqual(status, 0)
                # The whole canvas is taller than the plane for every border
                # but 8 PX: the passes skipped those photos before the inset.
                if (kind, value) != (0, 8):
                    self.assertGreater(g.height, self.PLANE_HEIGHT)
                self.assertLessEqual(g.content_width, self.PLANE_WIDTH)
                self.assertLessEqual(g.content_height, self.PLANE_HEIGHT)
                self.assertLessEqual(g.stride, self.PLANE_PITCH)
                self.assertEqual(g.content_width % 2, 0)
                self.assertEqual((g.left * 2 + g.top * g.stride) % 16, 0)

    def test_without_shrink_only_eight_pixels_keeps_a_pass_pitch(self):
        status, g = self.geometry(kind=0, value=8)
        self.assertEqual(status, 0)
        self.assertEqual((g.content_width, g.content_height), (4896, 3264))
        self.assertLessEqual(g.stride, self.PLANE_PITCH)
        for kind, value in ((0, 64), (0, 128), (1, 5)):
            with self.subTest(kind=kind, value=value):
                status, g = self.geometry(kind=kind, value=value)
                self.assertEqual(status, 0)
                self.assertGreater(g.stride, self.PLANE_PITCH)

    def test_border_refusal_without_shrink_depends_on_the_image_size(self):
        # 10% at L 3:2 is refused (the MakerNote must not claim MATTE), the
        # same border at S composes: a stored border cannot be judged alone.
        status, _ = self.geometry(value=10)
        self.assertNotEqual(status, 0)
        status, g = self.geometry(width=2496, height=1664, value=10)
        self.assertEqual(status, 0)
        self.assertEqual((g.content_width, g.content_height), (2496, 1664))

    def test_packed_words_are_bright_neutral_gray_and_black(self):
        white = self.lib.matte_packed_word(Color(255, 255, 255))
        gray = self.lib.matte_packed_word(Color(128, 128, 128))
        black = self.lib.matte_packed_word(Color(0, 0, 0))
        for word in (white, gray, black):
            self.assertEqual(word & 0xff, word >> 8 & 0xff)
            self.assertEqual(word >> 16 & 0xff, word >> 24 & 0xff)
        self.assertEqual((white & 0xff, white >> 16 & 0xff, white >> 24 & 0xff), (255, 128, 128))
        self.assertEqual((gray & 0xff, gray >> 16 & 0xff, gray >> 24 & 0xff), (128, 128, 128))
        self.assertEqual((black & 0xff, black >> 16 & 0xff, black >> 24 & 0xff), (0, 128, 128))

    def test_packed_words_match_bt601_for_saturated_colors(self):
        for rgb in ((255, 0, 0), (0, 255, 0), (0, 0, 255), (250, 240, 215)):
            r, g, b = rgb
            word = self.lib.matte_packed_word(Color(*rgb))
            want = (round(0.299 * r + 0.587 * g + 0.114 * b),
                    round(128 - 0.168736 * r - 0.331264 * g + 0.5 * b),
                    round(128 + 0.5 * r - 0.418688 * g - 0.081312 * b))
            got = (word & 0xff, word >> 16 & 0xff, word >> 24 & 0xff)
            for have, expected in zip(got, want):
                self.assertLessEqual(abs(have - min(255, max(0, expected))), 1, rgb)


if __name__ == '__main__':
    unittest.main()
