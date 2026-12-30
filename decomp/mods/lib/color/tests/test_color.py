"""Host checks for the shared fixed-point full-range BT.601 conversions."""
import ctypes as ct
import random
from pathlib import Path
import unittest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[5]
LIB = Path(__file__).resolve().parents[1]


def clip(value, maximum):
    return min(maximum, max(0, value))


def rgb_to_ycbcr(red, green, blue, maximum, midpoint):
    return (
        clip(round(.299 * red + .587 * green + .114 * blue), maximum),
        clip(round(midpoint - .168736 * red - .331264 * green + .5 * blue), maximum),
        clip(round(midpoint + .5 * red - .418688 * green - .081312 * blue), maximum),
    )


def ycbcr_to_rgb(y, cb, cr):
    cb -= 128
    cr -= 128
    return tuple(clip(round(value), 255) for value in
                 (y + 1.402 * cr, y - .344136 * cb - .714136 * cr, y + 1.772 * cb))


def chroma_to_rgb_delta(cb, cr):
    return tuple(round(value) for value in
                 (1.402 * cr, -.344136 * cb - .714136 * cr, 1.772 * cb))


class ColorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        fixture = HostObject((LIB / 'tests/fixture.c').relative_to(ROOT),
                             ('-fPIC', '-std=c99', '-Wall', '-Wextra', '-Werror'),
                             (LIB / 'include',))
        library = HostBuilder(ROOT).build_library(HostLink('color', (fixture,)))
        cls.lib = ct.CDLL(str(library))
        cls.lib.fm_color_test_rgb_to_ycbcr.argtypes = (ct.c_uint, ct.c_uint, ct.c_uint,
                                                       ct.POINTER(ct.c_ubyte))
        cls.lib.fm_color_test_rgb_to_ycbcr16.argtypes = (ct.c_uint, ct.c_uint, ct.c_uint,
                                                         ct.POINTER(ct.c_uint))
        cls.lib.fm_color_test_ycbcr_to_rgb.argtypes = (ct.c_uint, ct.c_uint, ct.c_uint,
                                                       ct.POINTER(ct.c_ubyte))
        cls.lib.fm_color_test_chroma_delta.argtypes = (ct.c_int, ct.c_int, ct.POINTER(ct.c_int))
        cls.lib.fm_color_test_chroma_delta_q12.argtypes = (ct.c_int, ct.c_int, ct.POINTER(ct.c_int))
        cls.lib.fm_color_test_fixed_word.restype = ct.c_uint

    def test_rgb_to_ycbcr_is_within_one_level_of_float_bt601(self):
        rng = random.Random(601)
        samples = [(0, 0, 0), (255, 255, 255), (255, 0, 0), (0, 255, 0), (0, 0, 255)]
        samples.extend(tuple(rng.randrange(256) for _ in range(3)) for _ in range(20000))
        for rgb in samples:
            actual = (ct.c_ubyte * 3)()
            self.lib.fm_color_test_rgb_to_ycbcr(*rgb, actual)
            expected = rgb_to_ycbcr(*rgb, 255, 128)
            for have, want in zip(actual, expected):
                self.assertLessEqual(abs(have - want), 1, (rgb, tuple(actual), expected))

    def test_ycbcr_to_rgb_is_within_one_level_of_float_bt601(self):
        rng = random.Random(602)
        samples = [(y, cb, cr) for y, cb, cr in
                   ((0, 0, 0), (255, 255, 255), (128, 128, 128), (255, 128, 128))]
        samples.extend(tuple(rng.randrange(256) for _ in range(3)) for _ in range(20000))
        for ycc in samples:
            actual = (ct.c_ubyte * 3)()
            self.lib.fm_color_test_ycbcr_to_rgb(*ycc, actual)
            expected = ycbcr_to_rgb(*ycc)
            for have, want in zip(actual, expected):
                self.assertLessEqual(abs(have - want), 1, (ycc, tuple(actual), expected))

    def test_rgb16_to_ycbcr_is_within_one_code_of_float_bt601(self):
        rng = random.Random(603)
        samples = [(0, 0, 0), (65535, 65535, 65535), (65535, 0, 0),
                   (0, 65535, 0), (0, 0, 65535)]
        samples.extend(tuple(rng.randrange(65536) for _ in range(3)) for _ in range(20000))
        for rgb in samples:
            actual = (ct.c_uint * 3)()
            self.lib.fm_color_test_rgb_to_ycbcr16(*rgb, actual)
            expected = rgb_to_ycbcr(*rgb, 65535, 32768)
            for have, want in zip(actual, expected):
                self.assertLessEqual(abs(have - want), 1, (rgb, tuple(actual), expected))

    def test_rgb16_blue_and_red_extremes_do_not_overflow(self):
        for rgb in ((0, 0, 65535), (65535, 0, 0), (0, 65535, 65535), (65535, 65535, 0)):
            actual = (ct.c_uint * 3)()
            self.lib.fm_color_test_rgb_to_ycbcr16(*rgb, actual)
            expected = rgb_to_ycbcr(*rgb, 65535, 32768)
            for have, want in zip(actual, expected):
                self.assertLessEqual(abs(have - want), 1, (rgb, tuple(actual), expected))

    def test_chroma_to_rgb_delta_is_within_one_level_of_float_bt601(self):
        rng = random.Random(604)
        samples = [(-128, -128), (-128, 127), (127, -128), (127, 127), (0, 0)]
        samples.extend((rng.randrange(-128, 128), rng.randrange(-128, 128)) for _ in range(20000))
        for cb, cr in samples:
            actual = (ct.c_int * 3)()
            self.lib.fm_color_test_chroma_delta(cb, cr, actual)
            expected = chroma_to_rgb_delta(cb, cr)
            for have, want in zip(actual, expected):
                self.assertLessEqual(abs(have - want), 1, ((cb, cr), tuple(actual), expected))

    def test_q12_chroma_to_rgb_delta_matches_float_bt601(self):
        rng = random.Random(605)
        samples = [(-128, -128), (-128, 127), (127, -128), (127, 127), (0, 0)]
        samples.extend((rng.randrange(-128, 128), rng.randrange(-128, 128)) for _ in range(20000))
        for cb, cr in samples:
            actual = (ct.c_int * 3)()
            self.lib.fm_color_test_chroma_delta_q12(cb, cr, actual)
            expected = (1.402 * cr, -.344136 * cb - .714136 * cr, 1.772 * cb)
            for have, want in zip(actual, expected):
                self.assertLessEqual(abs(have / 4096 - want), .02,
                                     ((cb, cr), tuple(actual), expected))

    def test_fixed_color_macro_is_a_constant_expression(self):
        self.assertEqual(self.lib.fm_color_test_fixed_word(), 0x8080ffff)


if __name__ == '__main__':
    unittest.main()
