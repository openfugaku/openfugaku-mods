#!/usr/bin/env python3
"""Check stock X70 1.10 handling of film IDs saved by the mod; no camera I/O.

Uses the existing strict Rust DriverHarness fixture without mod patches or
payloads. All settings writes affect only the fixture's RAM backup images.
"""
import argparse
import importlib.util
import itertools
import json
import unittest

from decomp.mods.lib.tests import film_fixture as film

# Saved film IDs to check: every built-in the generator emits (14-23); --ids replaces them.
IDS = range(film.gen.FIRST, film.gen.FIRST + film.gen.PROFILE_COUNT)


class StockRollbackTests(unittest.TestCase):
    def test_saved_new_ids_are_read_verbatim_and_conversion_falls_back(self):
        stock = film.Fixture()
        for selected, image, custom in itertools.product(IDS, range(2), range(8)):
            with self.subTest(selected=selected, image=image, custom=custom):
                self.assertEqual(stock.call(0x8aabb4, (0x19a, selected, image, custom)), 1)
                self.assertEqual(stock.call(0x8a40dc, (0x19a, image, 0, custom)), selected)
                for target in range(4):
                    stock.put(0xbe2110, 0)
                    self.assertEqual(stock.call(0x8b68bc, (0x19a, selected, 1, target)), 0)
                    self.assertEqual(stock.get(0xbe2110), 1)
                self.assertEqual(stock.call(0x8a40dc, (0x19a, image, 0, custom)), selected)
        for setting, selected, image in itertools.product(range(0x19d, 0x1a3), IDS, range(2)):
            with self.subTest(setting=setting, selected=selected, image=image):
                self.assertEqual(stock.call(0x8aabb4, (setting, selected, image, 7)), 1)
                self.assertEqual(stock.call(0x8a40dc, (setting, image, 0, 7)), selected)
                stock.put(0xbe2110, 0)
                self.assertEqual(stock.call(0x8b68bc, (setting, selected, 1, 3)), 0)
                self.assertEqual(stock.get(0xbe2110), 1)
                self.assertEqual(stock.call(0x8a40dc, (setting, image, 0, 7)), selected)

    def test_stock_shooting_reapplication_uses_provia(self):
        stock = film.Fixture()
        fw = film.Firmware(film.DEFAULT_ELF)
        modes = [fw.u32(0xab3ba4+i*4) for i in range(23)]
        # Control: the same path retains a supported Classic Chrome choice
        # in mode 0x2c; the fallback assertions below do not read untouched BSS.
        stock.put(0xca6cf0, 0x2c)
        stock.put(0xccd6ac, 13)
        stock.call(0x90f668, (0x2c,))
        self.assertEqual(stock.get(0xca6cf0+0x8c), 13)
        for mode, selected in itertools.product(modes, IDS):
            with self.subTest(mode=mode, selected=selected):
                stock.call(0x8aabb4, (0x19a, selected, 1, 7))
                stock.put(0xca6cf0, mode)
                stock.put(0xca6cf0+0x8c, 13)
                stock.put(0xccd6ac, selected)
                self.assertEqual(stock.call(0x8b6a20, (mode, 0x19a, selected)), 0)
                stock.call(0x90f668, (mode,))
                self.assertEqual(stock.get(0xca6cf0+0x8c), 0)
                self.assertEqual(stock.call(0x8a40dc, (0x19a, 1, 0, 7)), selected)

    def test_stock_processing_maps_new_ids_to_provia(self):
        reference, stock = film.Fixture(), film.Fixture()
        for selected, colour_space in itertools.product(IDS, (0, 1)):
            with self.subTest(selected=selected, colour_space=colour_space):
                reference.options(0, o10c=colour_space)
                stock.options(selected, o10c=colour_space)
                self.assertEqual(stock.get(stock.dev+0x108), 0)
                self.assertEqual(stock.get(stock.dev+0x114), 0)
                self.assertEqual(stock.processing(), reference.processing())


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--ids', metavar='FIRST-LAST', help='inclusive saved ID range, default every built-in')
    args = parser.parse_args()
    if args.ids:
        first, last = (int(v, 0) for v in args.ids.split('-'))
        IDS = range(first, last+1)
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(StockRollbackTests)
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    raise SystemExit(0 if result.wasSuccessful() else 1)
