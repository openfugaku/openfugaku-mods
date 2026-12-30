"""X-T1 stock graph includes real nonroot descriptors and refuses bad edges."""
from pathlib import Path
from hashlib import sha256
import struct
import unittest
from unittest.mock import patch

RESOURCES = Path(__file__).resolve().parents[1]
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError

from emulator.viewer.stock_menu import MenuLayout
from emulator.viewer.xt1_stock_menu import decode_child_descriptor


class Xt1StockGraphTests(unittest.TestCase):
    def test_xt1_graph_receipt_pins_the_selected_decoder_source(self):
        firmware = StockInputs('xt1-552')
        _ = firmware.graph
        relative = 'emulator/viewer/xt1_stock_menu.py'
        source = RESOURCES.parents[3] / relative
        self.assertEqual(firmware.inputs[relative], sha256(source.read_bytes()).hexdigest())

    def test_registered_xt1_graph_includes_the_553_child_of_root_24(self):
        firmware = StockInputs('xt1-552')
        graph = firmware.graph
        root = graph.roots[24]
        self.assertEqual(root, 0x00a146c0)
        self.assertEqual(graph.row(root, 8)['child'], 0x009ffd74)
        self.assertEqual(graph.nodes[0x009ffd74], dict(
            pointer=0x009ffd74, code=553, kind=0, setting=553, page_size=7,
            parent=root, rows=[
                dict(key=0, child=0, record=(0, 0, 0, 0, 0)),
                dict(key=1, child=0, record=(0, 0, 0, 0, 0)),
            ]))

    def test_registered_xt1_graph_refuses_an_invalid_nonzero_child(self):
        firmware = StockInputs('xt1-552')
        tree = firmware.fact('menu_tree')
        descriptor = tree['descriptor']
        layout = MenuLayout.checked(dict(
            size=descriptor['size'], fields=descriptor['fields'],
            row_size=descriptor['child_bytes'], row_key=0, row_child=4,
            caption_words=descriptor['record_bytes'] // 4,
            sentinel=descriptor['end_key'], max_kind=32, nowrap_flags=0))
        child = decode_child_descriptor(firmware.read, 0x009ffd74, layout)
        bad_child_field = child['item_array'] + 4
        original = firmware.read

        def changed(address, size):
            data = bytearray(original(address, size))
            if address <= bad_child_field and bad_child_field + 4 <= address + size:
                struct.pack_into('<I', data, bad_child_field - address, 0xf0000000)
            return bytes(data)

        with patch.object(firmware, 'read', side_effect=changed):
            with self.assertRaisesRegex(StockInputError,
                    'Invalid nonzero X-T1 stock menu child: Unmapped stock choice input'):
                _ = firmware.graph


if __name__ == '__main__':
    unittest.main()
