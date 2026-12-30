"""The X-T30 2.01 node reads a halfword index and a byte type code.

native_node reads through the located descriptor, so its field_bytes carry the
narrow fields; four-byte reads would splice kind|flags<<8|property<<16.
"""
import json
from pathlib import Path
import unittest

from decomp.mods.lib.resources.stock_choice_inputs import StockInputs  # noqa: E402  (path set above)
from tools.firmware_registry import RegistryError  # noqa: E402
from tools import firmware_registry, stock_facts

ROOT = Path(__file__).resolve().parents[5]
FACTS = stock_facts.firmware_file(firmware_registry.load('xt30-201'), 'facts.json')
DESCRIPTOR = dict(size=0x20, pointer_bytes=4, child_bytes=8, record_bytes=48,
                  end_key=0x7ffffffe,
                  fields=dict(menu_id=0, type_code=2, setting_id=4, rows_per_page=8,
                              flags_word=12, parent_pointer=16, item_array=20,
                              handlers_pointer=24),
                  field_bytes=dict(menu_id=2, type_code=1, setting_id=2))
# The SET-UP section list: menu id 0x4e, kind 0, setting 9, eight rows a page, no
# flag word, its section parent, then the row and resource arrays.
SETUP = (0x4e, 0, 9, 8, 0, 0x1375edc, 0x1387bcc, 0x1387c0c)


class Xt30NativeNode(unittest.TestCase):
    def target(self):
        try:
            return StockInputs('xt30-201')
        except (ValueError, RegistryError, OSError, KeyError) as error:
            self.skipTest(f'xt30-201 inputs are not materialized: {error}')

    def test_the_node_is_the_published_descriptor(self):
        item = json.loads(FACTS.read_text())['facts']['menu_tree']
        self.assertEqual(item['locator'], 'menu_table_header.tree')
        self.assertEqual(item['value']['descriptor'], DESCRIPTOR)

    def test_the_setup_list_reads_its_byte_type_code(self):
        self.assertEqual(self.target().native_node(0x13930b4), SETUP)


if __name__ == '__main__':
    unittest.main()
