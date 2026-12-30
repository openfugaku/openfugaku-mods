"""Host ctest for lib/clarity's staged XPP/XP4 pass (clarity_regs.c) at X-T3 L 3:2 capacity (6240 x 4160)."""
import ctypes as ct
from pathlib import Path
import unittest

import numpy as np

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
ROOT = LIB.parents[3]

from tools.ctest.ninja import HostBuilder, HostLink, HostObject  # noqa: E402
from decomp.mods.lib.clarity.tests import clarity_oracle as oracle  # noqa: E402
from decomp.mods.lib.clarity.tests import clarity_scenes as scenes  # noqa: E402

XT3_W, XT3_H = 6240, 4160
XT3_COLS, XT3_ROWS = 195, 130
XT3_CELLS = XT3_COLS * XT3_ROWS


class ShotXt3(ct.Structure):
    _fields_ = [
        ('width', ct.c_uint), ('height', ct.c_uint), ('shift', ct.c_uint),
        ('columns', ct.c_uint), ('rows', ct.c_uint), ('tone_base', ct.c_uint), ('quiet', ct.c_uint),
        ('table', (ct.c_byte * 512) * 51), ('gray', (ct.c_ubyte * 256) * 256),
        ('base', ct.c_ushort * XT3_CELLS),
        ('zoom', ct.c_uint),
    ]


class ScratchXt3(ct.Structure):
    _fields_ = [('plane', ct.c_ushort * XT3_CELLS), ('sums', ct.c_uint * XT3_COLS),
                ('chroma', ct.c_uint * (2 * (XT3_COLS + 1))), ('terms', ct.c_ushort * 256)]


def build_staged():
    flags = (
        '-fPIC', '-O2', '-fno-strict-aliasing', '-Wall', '-Wextra', '-Werror',
        '-Wno-unknown-pragmas', '-Wno-pointer-to-int-cast',
        f'-DX70_CLARITY_MAX_WIDTH={XT3_W}', f'-DX70_CLARITY_MAX_HEIGHT={XT3_H}',
        f'-DX70_CLARITY_MAX_COLUMNS={XT3_COLS}', f'-DX70_CLARITY_MAX_ROWS={XT3_ROWS}',
    )
    obj = HostObject(LIB / 'xpp/clarity_regs.c', flags, (LIB / 'include',), optional_warnings=False)
    library = HostBuilder(ROOT, cc='cc').build_library(HostLink('clarity_xpp_xt3', (obj,)))
    dll = ct.CDLL(str(library))
    u8p = ct.POINTER(ct.c_ubyte)
    dll.xpp_clarity_analyze_begin.argtypes = [u8p, ct.c_uint, ct.c_uint, ct.c_uint, ct.POINTER(ShotXt3)]
    dll.xpp_clarity_analyze_rows.argtypes = [u8p, ct.c_uint, ct.c_uint, ct.c_uint,
                                             ct.POINTER(ShotXt3), ct.POINTER(ScratchXt3)]
    dll.xpp_clarity_analyze_rows.restype = None
    dll.x70_clarity_base.argtypes = [u8p, ct.c_uint, ct.POINTER(ShotXt3), ct.POINTER(ScratchXt3)]
    dll.x70_clarity_base.restype = None
    dll.x70_clarity_prepare.argtypes = [ct.c_int, ct.POINTER(ShotXt3)]
    dll.x70_clarity_rows.argtypes = [ct.POINTER(ShotXt3), u8p, ct.c_uint, ct.c_uint, ct.c_uint]
    dll.x70_clarity_rows.restype = None
    return dll


class XppClarityStagedHostTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dll = build_staged()

    def test_staged_strips_match_oracle_with_padding(self):
        saved = (oracle.MAX_COLUMNS, oracle.MAX_ROWS)
        oracle.MAX_COLUMNS, oracle.MAX_ROWS = XT3_COLS, XT3_ROWS
        try:
            self._check_staged_strips()
        finally:
            oracle.MAX_COLUMNS, oracle.MAX_ROWS = saved

    def _check_staged_strips(self):
        dll = self.dll
        for width, height, value in ((3120, 128, 5), (1290, 97, -4), (6240, 48, 3)):
            scene = scenes.blobs(width, height)
            stride = width * 2 + 16
            raster = np.full((height, stride), 0x5a, np.uint8)
            raster[:, :width * 2] = scene.reshape(height, width * 2)
            shot, scratch = ShotXt3(), ScratchXt3()
            buf = raster.ctypes.data_as(ct.POINTER(ct.c_ubyte))
            self.assertEqual(dll.xpp_clarity_analyze_begin(buf, width, height, stride, ct.byref(shot)), 0)
            for first in range(0, height, 16):
                end = min(height, first + 16)
                dll.xpp_clarity_analyze_rows(buf, stride, first, end, ct.byref(shot), ct.byref(scratch))
            dll.x70_clarity_base(buf, stride, ct.byref(shot), ct.byref(scratch))
            self.assertEqual(dll.x70_clarity_prepare(value, ct.byref(shot)), 0)
            for first in range(0, height, 16):
                end = min(height, first + 16)
                row_ptr = raster[first:].ctypes.data_as(ct.POINTER(ct.c_ubyte))
                dll.x70_clarity_rows(ct.byref(shot), row_ptr, end - first, stride, first)

            expected, ref_b = oracle.apply(scene, value)
            n = shot.columns * shot.rows
            got_b = np.array(shot.base[:n], np.int64).reshape(shot.rows, shot.columns)
            self.assertTrue(np.array_equal(got_b, ref_b), (width, height, value))
            self.assertTrue(np.array_equal(raster[:, :width * 2].reshape(expected.shape), expected),
                            (width, height, value))
            self.assertTrue(np.all(raster[:, width * 2:] == 0x5a))

    def test_xt3_capacity_bounds(self):
        dll = self.dll
        shot = ShotXt3()
        dummy = (ct.c_ubyte * 16)()
        self.assertEqual(dll.xpp_clarity_analyze_begin(dummy, XT3_W, XT3_H, XT3_W * 2, ct.byref(shot)), 0)
        self.assertEqual((shot.shift, shot.columns, shot.rows), (5, XT3_COLS, XT3_ROWS))
        self.assertEqual(dll.xpp_clarity_analyze_begin(dummy, XT3_W + 2, 64, (XT3_W + 2) * 2, ct.byref(shot)), -22)
        self.assertEqual(dll.xpp_clarity_analyze_begin(dummy, 64, XT3_H + 1, 128, ct.byref(shot)), -22)


if __name__ == '__main__':
    unittest.main()
