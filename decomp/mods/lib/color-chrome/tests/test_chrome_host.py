"""Host ctest for lib/color-chrome (setting.c, color_chrome.c, packed.c) against law.py."""
import ctypes as ct
from pathlib import Path
import unittest

import numpy as np

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
ROOT = LIB.parents[3]

from tools.ctest.ninja import HostBuilder, HostLink, HostObject  # noqa: E402
from decomp.mods.lib.color_chrome import generate, law as model  # noqa: E402


class Packing(ct.Structure):
    """x70_chrome_order"""
    _fields_ = [('y0', ct.c_uint8), ('y1', ct.c_uint8), ('cb', ct.c_uint8), ('cr', ct.c_uint8)]


class Config(ct.Structure):
    _fields_ = [('words', ct.c_uint * 57)]


class Tables(ct.Structure):
    _fields_ = [
        ('map', ct.c_uint * (128 * 128)),
        ('gates', ct.c_uint * 256),
        ('config', Config),
        ('ready', ct.c_uint),
        ('dense', ct.c_uint),
    ]


def build_host():
    flags = ('-fPIC', '-O2', '-fno-strict-aliasing', '-Wall', '-Wextra', '-Werror',
             '-Wno-unknown-pragmas', '-Wno-pointer-to-int-cast')
    inc = (LIB / 'include', generate.host_include(), ROOT / 'decomp/mods/lib/color/include')
    objs = tuple(HostObject(p, flags, inc, optional_warnings=False) for p in (
        LIB / 'color_chrome.c',
        LIB / 'setting.c',
        LIB / 'packed.c',
        HERE / 'fixture/host_row.c',
    ))
    library = HostBuilder(ROOT, cc='cc').build_library(HostLink('color_chrome_xpp_host', objs))
    dll = ct.CDLL(str(library))
    dll.x70_chrome_setting.argtypes = [ct.c_uint, ct.c_void_p, ct.c_uint, ct.c_uint, ct.POINTER(Config)]
    dll.x70_chrome_prepare.argtypes = [ct.POINTER(Config), ct.POINTER(Tables)]
    dll.x70_chrome_rows_in_order.argtypes = [ct.POINTER(Tables), ct.c_void_p, ct.c_uint, ct.c_uint, ct.c_uint,
                                             ct.POINTER(Packing)]
    return dll


def run_rows(dll, tables, buffer, order):
    height, pairs, _ = buffer.shape
    return dll.x70_chrome_rows_in_order(ct.byref(tables), buffer.ctypes.data, pairs, height, buffer.strides[0],
                                        ct.byref(order))


class ChromeHostTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dll = build_host()
        cls.law = model.load()

    def test_every_setting_of_every_bank_builds_the_law_tables(self):
        cfg, tables = Config(), Tables()
        rng = np.random.default_rng(23)
        src = rng.integers(0, 256, (32, 64, 4), dtype=np.uint8)
        for bank, (reala, working) in enumerate(((False, False), (True, False), (True, True), (False, True))):
            for effect in range(3):
                for blue in range(3):
                    want = model.config(self.law, effect, blue, reala, working=working)
                    status = self.dll.x70_chrome_setting(bank, None, effect, blue, ct.byref(cfg))
                    self.assertEqual(status, int(want is not None))
                    if want is None:
                        continue
                    name = (bank, effect, blue)
                    self.assertEqual(list(cfg.words), want.words(), name)
                    self.assertEqual(self.dll.x70_chrome_prepare(ct.byref(cfg), ct.byref(tables)), 0)
                    table, shares, gates = model.tables(want)
                    words = np.frombuffer(tables.map, np.uint32)
                    self.assertTrue(np.array_equal(words >> 16, table), name)
                    self.assertTrue(np.array_equal(words & 0xffff, shares.astype(np.uint32) * 0x101), name)
                    buf = src.copy()
                    self.assertEqual(run_rows(self.dll, tables, buf, Packing(0, 1, 2, 3)), 0)
                    self.assertTrue(np.array_equal(buf, model.apply(src, table, shares, gates)), name)

    def test_fx_blue_levels_match_law_in_canonical_and_permuted_orders(self):
        dll = self.dll
        cfg, tables = Config(), Tables()
        self.assertEqual(dll.x70_chrome_setting(0, None, 0, 0, ct.byref(cfg)), 0)
        self.assertEqual(dll.x70_chrome_setting(0, None, 0, 3, ct.byref(cfg)), -22)

        rng = np.random.default_rng(17)
        src = rng.integers(0, 256, (32, 64, 4), dtype=np.uint8)
        for blue in (1, 2):
            want_cfg = model.config(self.law, 0, blue, False)
            t_ref, s_ref, g_ref = model.tables(want_cfg)
            expected = model.apply(src, t_ref, s_ref, g_ref)

            self.assertEqual(dll.x70_chrome_setting(0, None, 0, blue, ct.byref(cfg)), 1)
            self.assertEqual(dll.x70_chrome_prepare(ct.byref(cfg), ct.byref(tables)), 0)
            self.assertEqual(tables.ready, 1)

            # Canonical Y0 Y1 Cb Cr order (0x03020100) via row kernel.
            buf = src.copy()
            self.assertEqual(run_rows(dll, tables, buf, Packing(0, 1, 2, 3)), 0)
            self.assertTrue(np.array_equal(buf, expected), ('canonical', blue))

            # The C rows in YUYV order (0x03010200: Y0 Cb Y1 Cr).
            yuyv = src[..., [0, 2, 1, 3]].copy()
            self.assertEqual(run_rows(dll, tables, yuyv, Packing(0, 2, 1, 3)), 0)
            got_yuyv = yuyv[..., [0, 2, 1, 3]]
            self.assertTrue(np.array_equal(got_yuyv, expected), ('yuyv', blue))
            self.assertTrue(np.array_equal(got_yuyv[..., 2:], src[..., 2:]))


if __name__ == '__main__':
    unittest.main()
