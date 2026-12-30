"""EXIF exposure time and APEX describe the same reported integration."""
import ctypes as c
import math
import random
import unittest
from decomp.mods.software_nd.tests.test_planner import load_planner
class MetadataTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib=load_planner()
        cls.lib.software_nd_rational_tv.argtypes=[c.c_uint,c.c_uint,c.POINTER(c.c_int)]
    def test_native_duration_ratios_and_uint32_extremes(self):
        rng=random.Random(125)
        pairs=[(2,125),(16,15),(1,1),(1,32000),(16,1),(1,0xffffffff),(0xffffffff,1)]
        pairs += [(rng.randrange(1,1<<32),rng.randrange(1,1<<32)) for _ in range(5000)]
        for numerator,denominator in pairs:
            value=c.c_int(12345)
            self.assertEqual(self.lib.software_nd_rational_tv(numerator,denominator,value),0)
            self.assertLessEqual(abs(value.value/100-math.log2(denominator/numerator)),.00501,(numerator,denominator,value.value))
    def test_invalid_ratios_do_not_replace_the_callers_result(self):
        for numerator,denominator in [(0,1),(1,0),(0,0)]:
            value=c.c_int(12345)
            self.assertEqual(self.lib.software_nd_rational_tv(numerator,denominator,value),-22)
            self.assertEqual(value.value,12345)
if __name__=='__main__':unittest.main()
