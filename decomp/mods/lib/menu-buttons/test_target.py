"""The native menu binding must retain each body's complete stock list."""
import copy
import importlib.util
from pathlib import Path
import unittest

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('menu_buttons_generate', HERE / 'menu_buttons.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


class MenuButtonsTargetTests(unittest.TestCase):
    def test_x70_and_xe2s_keep_different_stock_tables(self):
        for fid, node, children, records, count in (
                ('x70-110', 0xa81364, 0xa953bc, 0xa8d9cc, 3),
                ('xe2s-111', 0xa8cd8c, 0xaa0dfc, 0xa992cc, 5)):
            with self.subTest(firmware=fid):
                firmware = generator.StockInputs(fid)
                result = generator.contract(firmware)
                self.assertEqual(result, dict(NODE=node, CHILDREN=children, RECORDS=records,
                    STOCK_ROWS=count, FIRST_KEY=5, CAPACITY=32,
                    CHILDREN_OFFSET=24, RECORDS_OFFSET=28, UI_MODES=0x28))
                rows = firmware.graph.nodes[node]['rows']
                self.assertTrue(all(row['key'] < result['FIRST_KEY'] for row in rows))

    def test_xh2s_appends_to_its_kind_ten_lp64_list(self):
        firmware = generator.StockInputs('xh2s-730')
        result = generator.contract(firmware)
        self.assertEqual(result, dict(NODE=0x1f25580, CHILDREN=0x1f24cc0, RECORDS=0x1f24e00,
            STOCK_ROWS=19, FIRST_KEY=0x245, CAPACITY=32,
            CHILDREN_OFFSET=0x20, RECORDS_OFFSET=0x28, UI_MODES=0x28))
        node = firmware.graph.nodes[result['NODE']]
        self.assertEqual(node['kind'], 10)
        self.assertTrue(all(row['key'] < result['FIRST_KEY'] for row in node['rows']))

    def test_x30_reuses_setup_without_replacing_native_fn_buttons(self):
        firmware = generator.StockInputs('x30-103')
        result = generator.contract(firmware)
        setup = firmware.fact('menu_tree')['nodes'][
            str(firmware.fact('menu_tree')['roles']['setup'])]
        self.assertEqual(result['NODE'], setup['address'])
        self.assertEqual(result['NODE'], firmware.symbol('ui_setup_menu_node'))
        self.assertNotEqual(result['NODE'], firmware.symbol('ui_qfn_fn_buttons_node'))
        self.assertEqual(result['FIRST_KEY'], 164)
        self.assertEqual(result['STOCK_ROWS'], 25)
        self.assertEqual(result['CHILDREN_OFFSET'], 32)
        self.assertEqual(result['RECORDS_OFFSET'], 36)

    def test_missing_role_refuses_instead_of_using_x70(self):
        firmware = generator.StockInputs('xe2s-111')
        firmware.document = copy.deepcopy(firmware.document)
        del firmware.document['facts']['menu_tree']['value']['roles']['button_dial']
        with self.assertRaisesRegex(generator.StockInputError, 'role unavailable'):
            generator.contract(firmware)

    def test_changed_stock_records_refuse_before_emitting_hook_words(self):
        firmware = generator.StockInputs('xe2s-111')
        firmware.document = copy.deepcopy(firmware.document)
        tree = firmware.document['facts']['menu_tree']['value']
        tree['nodes'][str(tree['roles']['button_dial'])]['records_sha256'] = '0' * 64
        with self.assertRaisesRegex(generator.StockInputError, 'graph bytes changed: records'):
            generator.contract(firmware)

    def test_different_descriptor_abi_refuses(self):
        firmware = generator.StockInputs('xe2s-111')
        firmware.document = copy.deepcopy(firmware.document)
        firmware.document['facts']['menu_tree']['value']['descriptor']['size'] = 40
        with self.assertRaisesRegex(generator.StockInputError, 'descriptor differs'):
            generator.contract(firmware)

    def test_different_terminator_refuses(self):
        firmware = generator.StockInputs('xe2s-111')
        firmware.document = copy.deepcopy(firmware.document)
        firmware.document['facts']['menu_tree']['value']['descriptor']['end_key'] = 0xffffffff
        with self.assertRaisesRegex(generator.StockInputError, 'terminator differs'):
            generator.contract(firmware)


if __name__ == '__main__':
    unittest.main()
