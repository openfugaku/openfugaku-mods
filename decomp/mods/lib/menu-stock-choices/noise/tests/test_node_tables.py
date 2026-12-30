"""NOISE REDUCTION replaces stock node tables only where their bytes match the checked layout."""
import importlib.util
from pathlib import Path
import struct
import unittest

MOD = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('noise_reduction_node_tables', MOD/'generate.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)
END = generator.END_KEY


class FakeFirmware:
    """Mapped bytes at fixed addresses; symbols name the nodes and tables."""

    def __init__(self, symbols, blocks):
        self.symbols = symbols
        self.blocks = blocks

    def symbol(self, name):
        return self.symbols[name]

    def read(self, address, size):
        for base, data in self.blocks.items():
            if base <= address and address + size <= base + len(data):
                return data[address-base:address-base+size]
        raise AssertionError(f'unmapped {address:#x}+{size:#x}')

    def fact(self, name):
        assert name == 'menu_tree'
        return {'descriptor': {'fields': {'item_array': 0x18, 'handlers_pointer': 0x1c}}}


def children(rows):
    return b''.join(struct.pack('<2I', key, child) for key, child in rows)


def node(children_address, records_address):
    raw = bytearray(0x40)
    raw[0x18:0x1c] = struct.pack('<I', children_address)
    raw[0x1c:0x20] = struct.pack('<I', records_address)
    return bytes(raw)


class NodeTableTests(unittest.TestCase):
    def setUp(self):
        self.symbols = {
            'ui_noise_reduction_menu_node': 0x1000, 'ui_noise_reduction_menu_children': 0x2000,
            'ui_noise_reduction_menu_records': 0x3000,
            'ui_noise_reduction_q_node': 0x1100, 'ui_noise_reduction_q_children': 0x2100,
            'ui_noise_reduction_q_records': 0x3100,
            'ui_shooting_menu_node': 0x5000,
        }
        stock = [(4, 0), (3, 0), (2, 0), (1, 0), (0, 0), (END, 0)]
        self.blocks = {
            0x1000: node(0x2000, 0x3000),
            0x1100: node(0x2100, 0x3100),
            0x2000: children(stock), 0x2100: children(stock),
            0x3000: bytes(8*4*5), 0x3100: bytes(8*4*5),
            0x5000: node(0x5800, 0), 0x5800: children([(0x20, 0x1000), (0x6b, 0x9999), (END, 0)]),
        }

    def fake(self):
        blocks = dict(self.blocks)
        return FakeFirmware(self.symbols, blocks)

    def test_stock_layout_yields_menu_key(self):
        firmware = self.fake()
        menu = generator.verify_node_table(firmware, 'ui_noise_reduction_menu')
        generator.verify_node_table(firmware, 'ui_noise_reduction_q')
        self.assertEqual(generator.parent_key(firmware, 'ui_shooting_menu_node', menu), 0x20)

    def test_changed_children_table_refuses(self):
        self.blocks[0x2000] = children([(4, 0), (3, 0), (2, 0), (1, 0), (0, 0), (5, 0), (END, 0)])
        with self.assertRaises(generator.StockInputError):
            generator.verify_node_table(self.fake(), 'ui_noise_reduction_menu')

    def test_node_not_pointing_at_its_tables_refuses(self):
        self.blocks[0x1100] = node(0x2000, 0x3100)
        with self.assertRaises(generator.StockInputError):
            generator.verify_node_table(self.fake(), 'ui_noise_reduction_q')

    def test_parent_listing_node_twice_refuses(self):
        self.blocks[0x5800] = children([(0x20, 0x1000), (0x21, 0x1000), (END, 0)])
        firmware = self.fake()
        menu = generator.verify_node_table(firmware, 'ui_noise_reduction_menu')
        with self.assertRaises(generator.StockInputError):
            generator.parent_key(firmware, 'ui_shooting_menu_node', menu)


if __name__ == '__main__':
    unittest.main()
