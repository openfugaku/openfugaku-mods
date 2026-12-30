"""The SHOOTING MENU binding accepts every direct row the selection ships."""
import json
import struct
import unittest
from elftools.elf.elffile import ELFFile

from . import test_pages as base

LIB, modtest = base.LIB, base.modtest


class ShootingCapacityTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB / 'tests/shooting-capacity-probe')
        cls.manifest = json.loads((cls.build / 'manifest.json').read_text())
        with (cls.build / 'mods.elf').open('rb') as stream:
            elf = ELFFile(stream)
            symbols = list(elf.get_section_by_name('.symtab').iter_symbols())
            cls.symbols = {symbol.name: symbol['st_value'] for symbol in symbols}
            cls.sizes = {symbol.name: symbol['st_size'] for symbol in symbols}
            cls.capacity_offset = struct.unpack('<8I', elf.get_section_by_name(
                '.x70mod.menu_bindings_layout').data())[6]

    setUp = base.PagesTests.setUp
    call = base.PagesTests.call
    put = base.PagesTests.put
    get = base.PagesTests.get
    var = base.PagesTests.var

    def test_thirteen_direct_shooting_rows_build(self):
        """All thirteen supported SHOOTING MENU rows bind without drops."""
        self.call('x70_menu_shooting_init')
        self.assertEqual(self.var('x70_menu_status'), 0)
        self.assertEqual(self.var('x70_menu_binding_count'), 1)
        nodes = [self.call('x70_menu_item_node', self.symbols[f'capacity_{index}'])
                 for index in range(13)]
        self.assertTrue(all(nodes), nodes)
        self.assertEqual(len(set(nodes)), 13)


if __name__ == '__main__':
    unittest.main()

