"""Located stock lists accept only the plain-list node kinds of the processor generation."""
import importlib.util
from pathlib import Path
import unittest

LIB = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('located_list', LIB / 'located_list.py')
located_list = importlib.util.module_from_spec(spec)
spec.loader.exec_module(located_list)
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs  # noqa: E402  (path set by located_list)


class LocatedListKindTests(unittest.TestCase):
    def test_x70_family_accepts_its_kind_zero_list(self):
        firmware = StockInputs('xe2s-111')
        self.assertEqual(located_list.plain_list_kinds(firmware), {0})
        self.assertEqual(located_list.contract(firmware, 'save_data', 'SAVE DATA SET-UP')['STOCK_ROWS'], 3)

    def test_xt30_accepts_kind_zero_and_four_lists(self):
        # SET-UP (0x13930b4) is kind 0 and BUTTON/DIAL (0x137e39c) is kind 4:
        # 0x1b05fec special-cases only kinds 6 and 10, and 0x1b05b84 walks the
        # rows without reading the kind.
        self.assertEqual(located_list.plain_list_kinds(StockInputs('xt30-201')), {0, 4})

    def test_xt30_located_menu_tree_publishes_roles_and_nodes(self):
        tree = StockInputs('xt30-201').fact('menu_tree')
        self.assertEqual((tree['roots_address'], tree['root_count'], tree['roots_layout']),
                         (0x1488344, 885, 'array'))
        self.assertEqual(tree['roles'], dict(setup=78, button_dial=373))
        self.assertEqual(len(tree['nodes']), 885)
        self.assertEqual(tree['nodes']['373']['address'], 0x137e39c)

    def test_xt30_located_contract_resolves_button_dial_without_menu_roots(self):
        # The array-layout menu_tree publishes its root table and per-node
        # hashes itself, so the contract resolves the BUTTON/DIAL role from
        # the located fact (verifying those hashes) with no menu_roots fact.
        firmware = StockInputs('xt30-201')
        self.assertIsNone(firmware.optional_fact('menu_roots'))
        tree = firmware.fact('menu_tree')
        located = tree['nodes'][str(tree['roles']['button_dial'])]
        value = located_list.contract(firmware, 'button_dial', 'BUTTON/DIAL')
        self.assertEqual(value['NODE'], 0x137e39c)
        self.assertEqual(value['NODE'], located['address'])
        self.assertEqual((value['CHILDREN'], value['RECORDS']),
                         (located['children'], located['records']))
        self.assertEqual(value['STOCK_ROWS'], located['row_count'])
        self.assertGreater(value['FIRST_KEY'], 0)

    def test_xt30_menu_tree_has_no_save_data_role(self):
        firmware = StockInputs('xt30-201')
        with self.assertRaisesRegex(located_list.StockInputError,
                                    'SAVE DATA SET-UP menu role unavailable'):
            located_list.save_data(firmware)

    def test_a_generation_without_checked_kinds_is_refused(self):
        class Xpp:
            firmware_id = 'xt2-441'

        with self.assertRaisesRegex(located_list.StockInputError,
                                    'no checked plain menu list kinds for xpp'):
            located_list.plain_list_kinds(Xpp())

    def test_x70_family_refuses_a_kind_ten_list(self):
        firmware = StockInputs('xe2s-111')
        stock = firmware.native_node

        def kind_ten(pointer):
            words = stock(pointer)
            return (words[0], 10) + tuple(words[2:])
        firmware.native_node = kind_ten
        # Root type verification reads native_node, so the kind-10 list is
        # refused as a root type mismatch before the located-list comparison.
        with self.assertRaisesRegex(located_list.StockInputError,
                                    'Located menu root type differs from checked stock bytes'):
            located_list.contract(firmware, 'save_data', 'SAVE DATA SET-UP')


if __name__ == '__main__':
    unittest.main()
