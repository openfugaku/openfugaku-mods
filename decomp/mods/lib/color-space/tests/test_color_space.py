"""lib/color-space: the compiled C against a float conversion of the same pixels. No emulator, camera or ARM."""
import ctypes as ct
import functools
from pathlib import Path
import unittest

import numpy as np

from decomp.mods.lib.color_space import generate
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]

TO_ADOBE, TO_SRGB = 0, 1


class Tables(ct.Structure):
    _fields_ = [('decode', ct.c_ushort * 4096), ('green', ct.c_ubyte * 4096), ('low', ct.c_ubyte * 4096),
                ('high', ct.c_ubyte * 4096), ('matrix', ct.c_int * 4), ('chroma_round', ct.c_int), ('dr', ct.c_int * 256), ('db', ct.c_int * 256),
                ('dg_cb', ct.c_int * 256), ('dg_cr', ct.c_int * 256)]


def build():
    obj = HostObject(LIB / 'color_space.c', ('-fPIC', '-O2', '-Wall', '-Wextra', '-Werror'),
                     (LIB / 'include', generate.host_include()),
                     optional_warnings=False)
    dll = ct.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink('color_space', (obj,)))))
    dll.x70_color_space_prepare.argtypes = [ct.c_uint, ct.POINTER(Tables)]
    dll.x70_color_space_rows.argtypes = [ct.POINTER(Tables), ct.POINTER(ct.c_ubyte), ct.c_uint, ct.c_uint, ct.c_uint]
    dll.x70_color_space_word.argtypes = [ct.POINTER(Tables), ct.c_uint]
    dll.x70_color_space_word.restype = ct.c_uint
    return dll


def convert(dll, packed, direction, padding=8):
    """The C on a copy of packed (height, pairs, 4); guard bytes after each row must survive."""
    t = Tables()
    assert dll.x70_color_space_prepare(direction, ct.byref(t)) == 0
    height, pairs, _ = packed.shape
    stride = pairs * 4 + padding
    raster = np.full(height * stride, 0xa7, np.uint8)
    rows = raster.reshape(height, stride)
    rows[:, :pairs * 4] = packed.reshape(height, -1)
    dll.x70_color_space_rows(ct.byref(t), raster.ctypes.data_as(ct.POINTER(ct.c_ubyte)), pairs, height, stride)
    assert np.all(rows[:, pairs * 4:] == 0xa7)
    return rows[:, :pairs * 4].reshape(packed.shape).copy()


@functools.cache
def decoders():
    """The X100VI curves, recovered from its firmware on first use: never at import, where every
    pytest worker would collect this module and keep the recovery's peak memory."""
    return generate.decoders()


def reference(packed, direction):
    """Float, through the X100VI block's curves and 3 x 3: each pixel's RGB in 1/16 codes and clamped as the C does, converted exactly, rounded to codes, then YCbCr
    with the pair's chroma averaged and rounded."""
    p = packed.astype(float)
    y, cb, cr = p[..., :2], p[..., 2:3] - 128, p[..., 3:4] - 128
    rgb = np.clip(np.rint(16 * np.stack([y + 1.402 * cr, y - 0.344136 * cb - 0.714136 * cr, y + 1.772 * cb], -1)) / 16, 0, 255)
    source, target = ('srgb', 'adobergb') if direction == TO_ADOBE else ('adobergb', 'srgb')
    m = generate.WORKING_TO_SRGB_Q10 / 1024
    m = m if source == 'adobergb' else np.linalg.inv(m)
    lin = np.clip(decoders()[source](rgb / 255) @ m.T, 0, 1)
    inv = lambda v: np.interp(v, decoders()[target](generate.GRID), generate.GRID)
    out = np.rint(inv(lin) * 255)
    yo = out @ [0.299, 0.587, 0.114]
    cbo = 128 + ((out[..., 2] - yo) / 1.772).mean(-1)
    cro = 128 + ((out[..., 0] - yo) / 1.402).mean(-1)
    # To sRGB is the X100VI's block: its Cb and Cr are truncated, not rounded.
    quantize = np.floor if direction == TO_SRGB else np.rint
    chroma = quantize(np.stack([cbo, cro], -1) + (1e-6 if direction == TO_SRGB else 0))
    return np.clip(np.concatenate([np.rint(yo), chroma], -1), 0, 255).astype(np.uint8)


def every_word(seed=0, pairs=4096, rows=64):
    rng = np.random.default_rng(seed)
    return rng.integers(0, 256, (rows, pairs, 4), dtype=np.uint8)


def full_path(t, words):
    """The row kernel's whole per-pixel path (no shortcut), in integers from the prepared tables."""
    dec, low, high = np.array(t.decode, np.int64), np.array(t.low, np.int64), np.array(t.high, np.int64)
    dr, db = np.array(t.dr, np.int64), np.array(t.db, np.int64)
    dgb, dgr, m = np.array(t.dg_cb, np.int64), np.array(t.dg_cr, np.int64), list(t.matrix)
    w = words.astype(np.int64)
    cb, cr = w >> 16 & 255, w >> 24
    c12, c16 = (lambda v: np.clip(v, 0, 4095)), (lambda v: np.clip(v, 0, 65535))
    enc = lambda x: np.where(x < 4096, low[np.minimum(x, 4095)], high[x >> 4])
    dg = (dgb[cb] + dgr[cr]) >> 12
    out = []
    for l in ((w & 255) << 4, (w >> 8 & 255) << 4):
        lg = dec[c12(l + dg)]
        r = enc(c16((m[0] * dec[c12(l + dr[cr])] + m[1] * lg + 8192) >> 14))
        b = enc(c16((m[2] * lg + m[3] * dec[c12(l + db[cb])] + 8192) >> 14))
        out.append((19595 * r + 38470 * enc(lg) + 7471 * b, r, b))
    (y0, r0, b0), (y1, r1, b1) = out
    sb = (((b0 + b1) << 16) - y0 - y1 + 128) >> 8
    sr = (((r0 + r1) << 16) - y0 - y1 + 128) >> 8
    c8 = lambda v: np.clip(v, 0, 255)
    return ((y0 + 32768) >> 16 | ((y1 + 32768) >> 16) << 8 | c8(128 + ((sb * 9246 + t.chroma_round) >> 23)) << 16 |
            c8(128 + ((sr * 11686 + t.chroma_round) >> 23)) << 24).astype(np.uint32)


class ColorSpaceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dll = build()

    def test_c_matches_the_float_conversion(self):
        packed = every_word()
        for direction in (TO_ADOBE, TO_SRGB):
            diff = np.abs(convert(self.dll, packed, direction).astype(int) - reference(packed, direction))
            # Off by one where a rounding boundary falls between the integer and float paths; two only at a
            # handful of clipped, far out of gamut words.
            self.assertLessEqual(diff.max(), 2, direction)
            self.assertLess((diff == 2).mean(), 1e-5, direction)
            self.assertLess((diff != 0).mean(), 0.03, direction)

    def test_a_color_keeps_its_fractions(self):
        """x70_color_space_color against the float block on fractional colors inside the RGB cube."""
        rng = np.random.default_rng(3)
        rgb = rng.uniform(0, 255, (20000, 3))
        y = rgb @ [0.299, 0.587, 0.114]
        ycc = np.c_[y, (rgb[:, 2] - y) / 1.772, (rgb[:, 0] - y) / 1.402]
        for direction in (TO_ADOBE, TO_SRGB):
            source, target = ('srgb', 'adobergb') if direction == TO_ADOBE else ('adobergb', 'srgb')
            m = generate.WORKING_TO_SRGB_Q10 / 1024
            lin = np.clip(decoders()[source](rgb / 255) @ (m if direction == TO_SRGB else np.linalg.inv(m)).T, 0, 1)
            out = np.interp(lin, decoders()[target](generate.GRID), generate.GRID) * 255
            yo = out @ [0.299, 0.587, 0.114]
            expected = np.c_[yo, (out[:, 2] - yo) / 1.772, (out[:, 0] - yo) / 1.402] - \
                [0, 0.5 * (direction == TO_SRGB), 0.5 * (direction == TO_SRGB)]
            got = np.empty_like(ycc)
            for i, color in enumerate(np.rint(ycc * 256).astype(int)):
                c = (ct.c_int * 3)(*color)
                self.dll.x70_color_space_color(direction, c)
                got[i] = [v / 256 for v in c]
            diff = np.abs(got - expected)
            self.assertLess(diff.mean(), 0.05, direction)
            self.assertLess(diff.max(), 0.6, direction)

    def test_neutrals_stay_neutral_and_round_trip(self):
        gray = np.zeros((1, 128, 4), np.uint8)
        gray[0, :, 0] = gray[0, :, 1] = np.arange(0, 256, 2)
        gray[0, :, 2:] = 128
        adobe = convert(self.dll, gray, TO_ADOBE)
        self.assertTrue(np.all(adobe[..., 2:] == 128))
        back = convert(self.dll, adobe, TO_SRGB)
        self.assertLessEqual(np.abs(back.astype(int) - gray).max(), 1)

    def test_a_word_converts_as_its_row_does(self):
        packed = np.random.default_rng(5).integers(0, 256, (4, 64, 4), dtype=np.uint8)
        for direction in (TO_ADOBE, TO_SRGB):
            t = Tables()
            assert self.dll.x70_color_space_prepare(direction, ct.byref(t)) == 0
            words = packed.view('<u4').ravel()
            one = np.array([self.dll.x70_color_space_word(ct.byref(t), int(w)) for w in words], np.uint32)
            self.assertTrue(np.array_equal(one.view(np.uint8).reshape(packed.shape),
                                           convert(self.dll, packed, direction)), direction)

    def test_to_srgb_truncates_chroma_and_keeps_neutrals(self):
        packed = every_word(seed=3, pairs=4096, rows=16)
        t = Tables()
        assert self.dll.x70_color_space_prepare(TO_SRGB, ct.byref(t)) == 0
        floored = convert(self.dll, packed, TO_SRGB).astype(int)
        t.chroma_round = 1 << 22
        rounded = packed.copy().reshape(-1)
        raster = np.ascontiguousarray(packed).copy()
        self.dll.x70_color_space_rows(ct.byref(t), raster.ctypes.data_as(ct.POINTER(ct.c_ubyte)), 4096, 16, 4096 * 4)
        step = raster.astype(int)[..., 2:] - floored[..., 2:]
        unclipped = (raster[..., 2:] > 0) & (raster[..., 2:] < 255)
        self.assertTrue(np.all((step == 0) | (step == 1)))
        self.assertAlmostEqual(step[unclipped].mean(), 0.5, delta=0.02)
        self.assertTrue(np.array_equal(raster[..., :2], floored[..., :2]))

    def test_shortcuts_give_the_full_path(self):
        """Gray pairs (every luma pair) and pairs with equal lumas skip work; their bytes are the full path's."""
        y0, y1 = np.meshgrid(np.arange(256), np.arange(256))
        gray = (y0.ravel() | y1.ravel() << 8 | 0x80800000).astype(np.uint32)
        rng = np.random.default_rng(11)
        y, c = rng.integers(0, 256, 65536), rng.integers(0, 65536, 65536)
        equal = (y | y << 8 | c << 16).astype(np.uint32)
        other = rng.integers(0, 1 << 32, 65536, dtype=np.uint64).astype(np.uint32)
        for direction in (TO_ADOBE, TO_SRGB):
            t = Tables()
            assert self.dll.x70_color_space_prepare(direction, ct.byref(t)) == 0
            for words in (gray, equal, other):
                packed = words.view(np.uint8).reshape(16, -1, 4)
                got = convert(self.dll, packed, direction).reshape(-1, 4).view('<u4').ravel()
                np.testing.assert_array_equal(got, full_path(t, words), direction)

    def test_unknown_direction_is_refused(self):
        self.assertEqual(self.dll.x70_color_space_prepare(2, ct.byref(Tables())), -22)


if __name__ == '__main__':
    unittest.main()
