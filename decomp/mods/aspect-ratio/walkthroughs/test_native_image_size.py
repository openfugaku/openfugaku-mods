"""Check compiled IMAGE SIZE enrollment against its actual native popup tables.

DriverHarness executes verified early initializers, with explicit payloads,
patches and RAM fixtures recorded by NativeFixture. This is table/constructor
validation, not a successful native walkthrough or option-commit substitute.
"""
from pathlib import Path
import struct
import unittest

ROOT = Path(__file__).resolve().parents[4]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.walkthroughs.inventory import Inventory


class NativeImageSizeInventoryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('aspect-ratio')
        cls.inventory = Inventory(cls.build)

    def test_all_three_views_share_real_immutable_choices_and_distinct_surfaces(self):
        fixture = NativeFixture(self.build, extra_sections=('overlay4a', 'overlay4b'),
                                max_instructions=2_000_000)
        rows = [row for row in self.inventory.native_settings.values()
                if row['mod'] == 'lib-menu-stock-choices/image-size-xt3']
        self.assertEqual(len(rows), 3)
        self.assertEqual({row['surface_name'] for row in rows}, {'menu', 'q', 'fn'})
        canonical = next(row for row in rows if row['owner'] == row['canonical'])
        children = set()
        for row in rows:
            with self.subTest(surface=row['surface_name']):
                self.assertEqual(row['canonical'], canonical['owner'])
                self.assertEqual(row['keys'], [1, 5, 9])
                self.assertEqual(row['values'], [0, 1, 2])
                self.assertEqual(row['value_address'], self.inventory.symbols['ui_input_settings']+0x58)
                pointer = fixture.get(row['node']+24)
                self.assertEqual(pointer, row['children'])
                children.add(pointer)
                self.assertEqual(struct.unpack('<8I', fixture.h.read(pointer, 32)),
                                 (1, 0, 5, 0, 9, 0, 0x7ffffffe, 0))
                self.assertEqual(fixture.get(row['node']+8), 0x18b)
        self.assertEqual(len(children), 1)
        self.assertEqual({(canonical['identity'], choice) for choice in range(3)}
                         & self.inventory.option_requirements,
                         {(canonical['identity'], 0), (canonical['identity'], 1), (canonical['identity'], 2)})
        self.assertTrue({(surface, canonical['identity']) for surface in ('menu', 'q', 'fn')}
                        <= self.inventory.requirements)


if __name__ == '__main__':
    unittest.main()
