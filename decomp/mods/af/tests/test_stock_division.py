"""Regression for the stock EABI helper replacing lib/libc's duplicate fallback."""
import unittest

from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from fujimod.emulator.registers import R1


class StockSignedDivision(unittest.TestCase):
    def test_stock_quotient_and_remainder(self):
        # Corpus 00bd6318.asm falls through into 00bd6320.asm. Stock section
        # bytes are verified by FirmwareHarness; no callee or MMIO substitutions.
        h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('section4',), ram_fixture=())
        for numerator, denominator in ((7, 3), (-7, 3), (7, -3), (-7, -3), (0, 3), (2147483647, 7)):
            with self.subTest(numerator=numerator, denominator=denominator):
                result = h.call(0x00bd6318, (numerator & 0xffffffff, denominator & 0xffffffff))
                self.assertTrue(result['returned'], result)
                quotient = abs(numerator) // abs(denominator)
                if (numerator < 0) != (denominator < 0):
                    quotient = -quotient
                remainder = numerator - quotient * denominator
                self.assertEqual(result['return_value'] & 0xffffffff, quotient & 0xffffffff)
                self.assertEqual(h.board.cpus[0].reg_read(R1), remainder & 0xffffffff)


if __name__ == '__main__':
    unittest.main()
