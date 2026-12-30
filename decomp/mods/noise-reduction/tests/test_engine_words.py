"""NOISE REDUCTION still-engine word filters, run through the mod's real routine in FirmwareHarness.

Pass levels: 1 LUMA NR OFF, 2 COLOR NR LOW, 3 SPECKLE NR ONLY, 4 NR OFF. The
library calls the word filter only while a level is active, so a stock pass never
reaches it. The rounding dither enables (FFF44300 bit 16, FFF4462c bit 24) are
checked on every level.

    .venv/bin/python decomp/mods/noise-reduction/tests/test_engine_words.py
"""
import struct
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
from tools.emulator.prepare.harness import FirmwareHarness   # noqa: E402
from tools.firmware_registry import firmware_for_source       # noqa: E402

from decomp.mods.lib.tests import modtest  # noqa: E402

STILL = 0xfff44000
FILTER = 'noise_reduction_word'
PASS_LEVEL = 'noise_reduction_pass_level'
LUMA_OFF, COLOR_LOW, SPECKLE, OFF = 1, 2, 3, 4
LEVELS = (LUMA_OFF, COLOR_LOW, SPECKLE, OFF)
DITHER = 0x300
DITHER_BIT = 1 << 16
FIRST_WIDE = 0x62c               # bit 0 first wide chroma pass, bit 24 chroma dither
CHROMA_DITHER_BIT = 1 << 24
SECOND_WIDE = 0x638              # bit 0 second wide chroma pass
STOCK_FIELDS = 0x20202020        # FFF44634 at ISO 3200+
MODES = 0x31110111               # FFF44500 at -2: modes 20 (bit 0), 19 (bit 4), 13 (bits 28-30)


def symbol(manifest, name):
    entry = next(s for s in manifest['symbols'] if s['name'] == name)
    return int(entry.get('load_address', entry['address']), 16)


class EngineWords(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('noise-reduction')
        cls.manifest = modtest.load_manifest(cls.build)
        cls.harnesses = {}

    def harness(self, level):
        if level not in self.harnesses:
            region = self.manifest['regions'][0]
            data = (self.build/region['file']).read_bytes()
            h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5'),
                                ram_fixture=(), payloads=((int(region['address'], 16), data),))
            h.replace_payload(symbol(self.manifest, PASS_LEVEL), struct.pack('<I', level), reason='host selects the pass level')
            self.harnesses[level] = h
        return self.harnesses[level]

    def filtered(self, level, offset, value):
        h = self.harness(level)
        result = h.call(symbol(self.manifest, FILTER), args=(STILL + offset, value), max_instructions=10000)
        self.assertTrue(result['returned'] and not result.get('failure'), result.get('failure'))
        return result['return_value']

    def test_every_level_zeroes_the_luma_stages_and_keeps_the_dither(self):
        for level in LEVELS:
            for offset in (0x01c, 0x020, 0x024, 0x028, 0x228):
                self.assertEqual(self.filtered(level, offset, 0xabcdef01), 0, (level, hex(offset)))
            self.assertEqual(self.filtered(level, DITHER, DITHER_BIT), DITHER_BIT, level)
            self.assertEqual(self.filtered(level, FIRST_WIDE, CHROMA_DITHER_BIT) & CHROMA_DITHER_BIT,
                             CHROMA_DITHER_BIT, level)

    def test_luma_off_keeps_every_color_stage(self):
        self.assertEqual(self.filtered(LUMA_OFF, 0x634, STOCK_FIELDS), STOCK_FIELDS)
        self.assertEqual(self.filtered(LUMA_OFF, FIRST_WIDE, 1), 1)
        self.assertEqual(self.filtered(LUMA_OFF, SECOND_WIDE, 1), 1)
        self.assertEqual(self.filtered(LUMA_OFF, 0x500, MODES), MODES)

    def test_color_low_keeps_one_wide_pass_at_its_weakest(self):
        self.assertEqual(self.filtered(COLOR_LOW, 0x634, 0x20181818), 0x3f3f3f3f)
        self.assertEqual(self.filtered(COLOR_LOW, 0x634, STOCK_FIELDS), 0x3f3f3f3f)
        self.assertEqual(self.filtered(COLOR_LOW, 0x634, 0xc0c0c0c0), 0xffffffff)
        self.assertEqual(self.filtered(COLOR_LOW, FIRST_WIDE, 1), 1)
        self.assertEqual(self.filtered(COLOR_LOW, SECOND_WIDE, 1), 0)
        self.assertEqual(self.filtered(COLOR_LOW, 0x500, MODES), MODES)

    def test_speckle_keeps_only_the_median(self):
        self.assertEqual(self.filtered(SPECKLE, FIRST_WIDE, 1), 0)
        self.assertEqual(self.filtered(SPECKLE, SECOND_WIDE, 1), 0)
        self.assertEqual(self.filtered(SPECKLE, 0x500, MODES), 0x01110110)
        self.assertEqual(self.filtered(SPECKLE, 0x634, STOCK_FIELDS), STOCK_FIELDS)

    def test_off_clears_every_color_stage(self):
        self.assertEqual(self.filtered(OFF, FIRST_WIDE, 1), 0)
        self.assertEqual(self.filtered(OFF, SECOND_WIDE, 1), 0)
        self.assertEqual(self.filtered(OFF, 0x500, MODES), 0x01110100)
        self.assertEqual(self.filtered(OFF, 0x500, 0xffffffff), 0xffffffff & ~0x70000011)
        self.assertEqual(self.filtered(OFF, 0x634, STOCK_FIELDS), STOCK_FIELDS)


if __name__ == '__main__':
    unittest.main()
