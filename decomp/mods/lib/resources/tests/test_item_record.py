"""lib-resources' target item-record adapters match the stock record reader."""
import json
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[5]
TOOLS = ROOT / 'decomp/tools'

from tools.bringup.locators.corpus import Corpus
from decomp.tools import mod
from tools import firmware_registry, stock_facts

LIB = ROOT / 'decomp/mods/lib/resources'
# overlay_draw_resource_item per adapter: firmware, unit, body address.
READERS = {
    'item-record-x70': ('x70-110', 'main', 0x019cb708),
    'item-record-x30': ('x30-103', 'overlay47', 0x019eb744),
}
# overlay_initialize_resource_item per adapter that keeps the stock initializer:
# a field the drawer does not read cites the initializer's store instead.
INITIALIZERS = {'item-record-x70': 0x019cb8b8}
# Fields of an adapter with an inlined initializer: the X70 field it copies and
# the shift every field of the record takes.
SHIFTED = {'item-record-x30': {'value': ('item-record-x70', -4)}}
FIELD = re.compile(r'^\s+[^;]+ (\w+)(?:\[[^]]+\])?;\s+/\* (0x[0-9a-f]+) (ldr\w*|str\w*)\s+(0x[0-9a-f]+) \*/$')
ASSERT = re.compile(r'^X70_ITEM_RECORD_FIELD\((\w+), (0x[0-9a-f]+)\);$')


def header(name):
    body = name.removeprefix('item-record-')
    return (LIB / name / 'include' / f'x70_item_record_{body}.h').read_text()


class ItemRecordTests(unittest.TestCase):
    def test_x30_records_only_on_x30_and_x100t(self):
        library = mod.load_lib('resources')
        x30_layout = {'x30-103', 'x100t-111'}
        for path in sorted((ROOT / 'decomp/mods/targets').glob('*.json')):
            try:
                selected = mod._target_libraries(library, dict(name=path.stem), required=True)
            except mod.TargetLibraryError:
                continue  # lib-resources is not ported to this target
            records = [name for name in selected if name.startswith('resources/item-record-')]
            with self.subTest(target=path.stem):
                if path.stem in x30_layout:
                    self.assertEqual(records, ['resources/item-record-x30'])
                else:
                    self.assertNotIn('resources/item-record-x30', records)

    def test_reader_is_the_located_target_symbol(self):
        facts = json.loads(stock_facts.firmware_file(firmware_registry.load('x30-103'), 'facts.json').read_text())
        symbol = facts['facts']['mod_symbols']['value']['symbols']['overlay_draw_resource_item']
        self.assertEqual((symbol['unit'], symbol['address'], symbol['reference_address']),
                         ('overlay47', READERS['item-record-x30'][2], READERS['item-record-x70'][2]))

    def test_every_field_is_the_stock_load_at_its_offset(self):
        for name, (firmware, unit, body) in READERS.items():
            text = header(name)
            fields = {m[1]: (int(m[2], 16), m[3], int(m[4], 16))
                      for m in map(FIELD.match, text.splitlines()) if m}
            asserted = {m[1]: int(m[2], 16) for m in map(ASSERT.match, text.splitlines()) if m}
            shifted = SHIFTED.get(name, {})
            for field, (source, shift) in shifted.items():
                with self.subTest(record=name, field=field):
                    source_offsets = {m[1]: int(m[2], 16) for m in map(ASSERT.match, header(source).splitlines()) if m}
                    self.assertEqual(asserted[field], source_offsets[field] + shift)
            self.assertEqual(set(fields), set(asserted) - set(shifted), name)
            self.assertEqual({k: v[0] for k, v in fields.items()}, {k: asserted[k] for k in fields}, name)
            view = Corpus(firmware).in_unit(unit)
            for field, (offset, mnemonic, address) in fields.items():
                with self.subTest(record=name, field=field):
                    if mnemonic.startswith('str'):
                        start = INITIALIZERS[name]
                        self.assertTrue(start <= address < start + 0x100)
                    else:
                        self.assertTrue(body <= address < body + 0x1b0)
                    instruction = view.instructions(address, 4)[0]
                    self.assertEqual(instruction.mnemonic, mnemonic)
                    load = re.search(r'\[r4(?:, #(\w+))?\]$', instruction.op_str)
                    self.assertIsNotNone(load, instruction.op_str)
                    self.assertEqual(int(load[1] or '0', 0), offset, instruction.op_str)

    def test_keep_color_sentinel_and_record_size(self):
        cases = {'item-record-x70': (0xaa, (0x019cb764, 0x019cb77c), 0x01a05a4c, 0x74),
                 'item-record-x30': (0xa4, (0x019eb7a0, 0x019eb7b8), 0x01a33eb4, 0x70)}
        for name, (color, compares, clear, size) in cases.items():
            firmware, unit, _ = READERS[name]
            text = header(name)
            view = Corpus(firmware).in_unit(unit)
            with self.subTest(record=name):
                self.assertIn(f'#define X70_ITEM_RECORD_NO_COLOR {color:#x}\n', text)
                self.assertIn(f'sizeof(struct x70_item_record) == {size:#x}', text)
                for address in compares:
                    instruction = view.instructions(address, 4)[0]
                    self.assertEqual((instruction.mnemonic, instruction.op_str),
                                     ('cmp', f'r0, #{color:#x}'))
                instruction = view.instructions(clear, 4)[0]
                self.assertEqual((instruction.mnemonic, instruction.op_str),
                                 ('mov', f'r2, #{size:#x}'))


if __name__ == '__main__':
    unittest.main()
