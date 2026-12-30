"""Exposure follows the aspect crop: lib/metering/xpp/frame.c on the host.

The same fold the X70's metering.c applies to its AE grid, ported to the X-T20
primary-cell read. The X-T20 emulator probe (work/opencode/xt20-cap21-parity02-01,
probe_crop_fold.py) shows the wiring on a booted card; this checks the math and
the zone shares without a camera.
"""
import ctypes
from pathlib import Path
import unittest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[6]
LIBRARY = Path(__file__).resolve().parents[2]
INCLUDES = (LIBRARY / "include", LIBRARY / "xpp/include", LIBRARY / "history/include",
            LIBRARY.parent / "capture-crop/include", LIBRARY.parent / "queue-tags/include")
FLAGS = ("-fPIC", "-Wall", "-Wextra", "-Werror")
INSIDE, CORNER = 8 + 8 * 16, 0


class Frame(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        objects = (HostObject((LIBRARY / "xpp/frame.c").relative_to(ROOT), FLAGS, INCLUDES),
                   HostObject((LIBRARY / "xpp/tests/frame_driver.c").relative_to(ROOT), FLAGS, INCLUDES),
                   HostObject((LIBRARY.parent / "capture-crop/geometry.c").relative_to(ROOT), FLAGS, INCLUDES))
        library = HostBuilder(ROOT, cc="cc").build_library(HostLink("metering-frame", objects))
        cls.lib = ctypes.CDLL(str(library))
        cls.lib.test_aspect.argtypes = (ctypes.c_uint, ctypes.c_uint)
        cls.lib.FM_metering_xpp_frame_update.argtypes = ()
        cls.lib.FM_metering_xpp_frame_cell.argtypes = (
            ctypes.POINTER(ctypes.c_short), ctypes.c_uint, ctypes.c_int)
        cls.probe = (ctypes.c_uint * 6).in_dll(cls.lib, "FM_metering_xpp_frame_probe")

    def job(self, values=None):
        """One 16x16 grid read: update the shares, then fold every cell."""
        self.lib.FM_metering_xpp_frame_update()
        for cell in range(256):
            value = ctypes.c_short(1000 if values is None else values[cell])
            self.lib.FM_metering_xpp_frame_cell(ctypes.byref(value), cell, 0)
            if values is not None:
                values[cell] = value.value

    def test_3_2_is_stock_metring(self):
        self.lib.test_aspect(3, 2)
        before = list(self.probe)
        values = [1000] * 256
        self.job(values)
        self.assertEqual(self.probe[1], before[1])          # no grid job framed
        self.assertEqual(values, [1000] * 256)              # nothing folded

    def test_1_1_folds_the_corners_toward_the_crop_average(self):
        self.lib.test_aspect(1, 1)
        self.job()                                          # first job builds the reference
        self.assertEqual(self.probe[2], 0)                  # corner zone: outside
        self.assertEqual(self.probe[3], 256)                # center zone: inside
        self.assertEqual(self.probe[4], 1000)               # the flat grid's average
        values = [1000] * 256
        values[CORNER] = 2000                              # a light source outside the 1:1 frame
        self.job(values)
        # keep = 0 + 26/256 of the difference: 1000 + 26*(2000-1000)/256 = 1101
        self.assertEqual(values[CORNER], 1101)
        self.assertEqual(values[INSIDE], 1000)              # inside zones keep their value

    def test_16_9_folds_only_the_letterbox_rows(self):
        self.lib.test_aspect(16, 9)
        self.job()
        self.assertEqual(self.probe[2], 0)                  # top-left zone is above the frame
        self.assertEqual(self.probe[3], 256)
        values = [1000] * 256
        values[0] = 3000                                    # outside, vertical (row 0)
        values[INSIDE] = 3000                               # inside
        self.job(values)
        self.assertEqual(values[0], 1000 + 26 * 2000 // 256)
        self.assertEqual(values[INSIDE], 3000)


if __name__ == '__main__':
    unittest.main()
