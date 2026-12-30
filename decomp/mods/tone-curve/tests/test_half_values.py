"""Host arithmetic tests for signed half units, independently of firmware execution."""
import ctypes
from pathlib import Path
import unittest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]


class HalfValues(unittest.TestCase):
    def test_every_half_and_bounds(self):
        obj = HostObject(MOD / 'values.c', ('-fPIC',), optional_warnings=False)
        library = HostBuilder(ROOT, cc='cc').build_library(HostLink('tone-curve-values', (obj,)))
        values = ctypes.CDLL(str(library))
        for half in range(-4,9):
            out=ctypes.create_string_buffer(6)
            values.tone_curve_format(out,half)
            self.assertEqual(out.value.decode(),f'{half/2:+g}' if half else '0')
            for top in (4,8):
                self.assertEqual(values.tone_curve_step(half,1,top),min(top,half+1))
                self.assertEqual(values.tone_curve_step(half,-1,top),min(top,max(-4,half-1)))
        out=ctypes.create_string_buffer(16)
        values.tone_curve_row_value(out,3,-3)
        self.assertEqual(out.value,b'H+1.5 S-1.5')
