"""Why COLOR CHROME is idle on an untoned ACROS (color_chrome.c gray()): lib/color-chrome's C leaves every gray pair
(Cb = Cr = 128, any Y0 and Y1) unchanged at every bank, COLOR CHROME and FX BLUE level and film family."""
import ctypes as ct
from pathlib import Path
import unittest

import numpy as np

DIRECTORY = Path(__file__).resolve().parents[1]
ROOT = DIRECTORY.parents[2]
LIB = DIRECTORY.parent / 'lib/color-chrome'
from decomp.mods.lib.color_chrome import generate  # noqa: E402
from tools.ctest.ninja import HostBuilder, HostLink, HostObject  # noqa: E402

BANKS, LEVELS = 4, 3


class Tables(ct.Structure):
    _fields_ = [('map', ct.c_uint * (128 * 128)), ('gates', ct.c_uint * 256), ('config', ct.c_uint * 57),
                ('ready', ct.c_uint), ('dense', ct.c_uint)]


def build():
    flags = ('-fPIC', '-O2', '-fno-strict-aliasing')
    includes = (LIB / 'include', generate.host_include(), DIRECTORY.parent / 'lib/color/include')
    objects = tuple(HostObject(LIB / name, flags, includes, optional_warnings=False)
                    for name in ('color_chrome.c', 'setting.c', 'arch/aarch64/row.c'))
    dll = ct.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink('color_chrome_gray', objects))))
    dll.x70_chrome_setting.argtypes = [ct.c_uint, ct.c_void_p, ct.c_uint, ct.c_uint, ct.c_void_p]
    dll.x70_chrome_family_law.argtypes = [ct.c_uint]
    dll.x70_chrome_family_law.restype = ct.c_void_p
    dll.x70_chrome_prepare.argtypes = [ct.c_void_p, ct.POINTER(Tables)]
    dll.x70_chrome_rows.argtypes = [ct.POINTER(Tables), ct.c_void_p, ct.c_uint, ct.c_uint, ct.c_uint]
    return dll


def families():
    text = (generate.host_include() / generate.HEADER).read_text()
    return int(text.split('#define X70_CHROME_FAMILIES', 1)[1].split()[0])


class GrayTests(unittest.TestCase):
    def test_every_gray_pair_is_unchanged_at_every_setting(self):
        dll = build()
        y0, y1 = np.meshgrid(np.arange(256, dtype=np.uint32), np.arange(256, dtype=np.uint32), indexing='ij')
        gray = (y0 | y1 << 8 | 128 << 16 | 128 << 24).astype(np.uint32).reshape(256, 256)
        settings = 0
        for family in range(families() + 1):
            law = dll.x70_chrome_family_law(family)
            for bank in range(BANKS):
                for effect in range(LEVELS):
                    for blue in range(LEVELS):
                        config, tables = (ct.c_uint * 57)(), Tables()
                        if dll.x70_chrome_setting(bank, law, effect, blue, config) != 1:
                            continue
                        self.assertEqual(dll.x70_chrome_prepare(config, ct.byref(tables)), 0)
                        rows = gray.copy()
                        self.assertEqual(dll.x70_chrome_rows(ct.byref(tables), rows.ctypes.data, 256, 256, 1024), 0)
                        self.assertTrue(np.array_equal(rows, gray), (family, bank, effect, blue))
                        settings += 1
        self.assertGreaterEqual(settings, BANKS * LEVELS * LEVELS - 2)


if __name__ == '__main__':
    unittest.main()
