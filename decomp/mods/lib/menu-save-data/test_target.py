"""The SAVE DATA SET-UP binding keeps each body's stock list and appends above its keys."""
import copy
import importlib.util
from pathlib import Path
import unittest

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('menu_save_data_generate', HERE / 'menu_save_data.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


class MenuSaveDataTargetTests(unittest.TestCase):
    def test_located_lists_differ_by_body(self):
        for fid, node, children, records in (
                ('x70-110', 0xa9928c, 0xa828e0, 0xa98884),
                ('xe2s-111', 0xaa4fc0, 0xa8e248, 0xaa4560)):
            with self.subTest(firmware=fid):
                firmware = generator.StockInputs(fid)
                result = generator.contract(firmware)
                self.assertEqual(result, dict(NODE=node, CHILDREN=children, RECORDS=records,
                    STOCK_ROWS=3, FIRST_KEY=5, CAPACITY=32,
                    CHILDREN_OFFSET=24, RECORDS_OFFSET=28, UI_MODES=0x28, REUSES_SETUP=0))
                rows = firmware.graph.nodes[node]['rows']
                self.assertTrue(all(row['key'] < result['FIRST_KEY'] for row in rows))

    def test_xh2s_appends_to_its_kind_ten_lp64_list(self):
        firmware = generator.StockInputs('xh2s-730')
        result = generator.contract(firmware)
        self.assertEqual(result, dict(NODE=0x1f2a018, CHILDREN=0x1f29c28, RECORDS=0x1f29cb8,
            STOCK_ROWS=8, FIRST_KEY=0x247, CAPACITY=32,
            CHILDREN_OFFSET=0x20, RECORDS_OFFSET=0x28, UI_MODES=0x28, REUSES_SETUP=0))
        node = firmware.graph.nodes[result['NODE']]
        self.assertEqual(node['kind'], 10)
        self.assertTrue(all(row['key'] < result['FIRST_KEY'] for row in node['rows']))

    def test_x100t_reuses_its_set_up_list(self):
        firmware = generator.StockInputs('x100t-111')
        result = generator.contract(firmware)
        self.assertEqual(result['NODE'], 0xaa1f7c)
        self.assertEqual(result['STOCK_ROWS'], 21)
        self.assertEqual(result['REUSES_SETUP'], 1)
        self.assertGreater(result['FIRST_KEY'], 0xa4)

    def test_missing_role_refuses(self):
        firmware = generator.StockInputs('xe2s-111')
        firmware.document = copy.deepcopy(firmware.document)
        del firmware.document['facts']['menu_tree']['value']['roles']['save_data']
        with self.assertRaisesRegex(generator.StockInputError, 'SAVE DATA SET-UP menu role unavailable'):
            generator.contract(firmware)


if __name__ == '__main__':
    unittest.main()
