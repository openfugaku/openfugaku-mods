"""AUTO minimum shutter against the X-T3 5.11 rule (NOTES.md), host only."""
import ctypes
import math
from pathlib import Path
import struct
import unittest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def xt3_tv100(focal_mm):
    """0x11aa364 then 0x11a99d8 in single precision, truncated toward zero."""
    x = f32(150 * focal_mm)
    quotient = f32(100.0 / x)
    return int(-f32(f32(f32(math.log(quotient)) / f32(math.log(2.0))) * 100.0))


class AutoTv(unittest.TestCase):
    def test_matches_xt3_rule_inside_the_stock_list(self):
        obj = HostObject(MOD / 'auto_tv.c', ('-fPIC', f'-I{MOD}'), optional_warnings=False)
        library = ctypes.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(
            HostLink('iso-auto-min-shutter-tv', (obj,)))))
        for focal in range(1, 2001):
            expected = min(900, max(200, xt3_tv100(focal)))
            got = library.FM_minShutterAutoTv100(focal)
            self.assertLessEqual(abs(got - expected), 1, focal)
            if got != expected:  # only where 100 * log2(1.5 f) sits on an integer
                self.assertLess(abs(100 * math.log2(1.5 * focal) - round(100 * math.log2(1.5 * focal))), 1e-3, focal)
        # 1/(1.5 f): 18 mm -> 1/27 (475), 23 mm -> 1/34.5 (510), 50 mm -> 1/75 (622).
        self.assertEqual([library.FM_minShutterAutoTv100(f) for f in (1, 18, 23, 50, 400)], [200, 475, 510, 622, 900])


if __name__ == '__main__':
    unittest.main()
