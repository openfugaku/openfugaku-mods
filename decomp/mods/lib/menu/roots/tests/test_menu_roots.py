"""Menu card-page root ids from the selected stock root table; passive ROM reads."""
import importlib.util
from pathlib import Path
import unittest
from unittest.mock import patch

MENU = Path(__file__).resolve().parents[1]
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError

spec = importlib.util.spec_from_file_location('menu_roots_generate', MENU / 'generate.py')
menu_roots = importlib.util.module_from_spec(spec)
spec.loader.exec_module(menu_roots)

PROFILE = dict(fn_view_root=166, picker_root=168, menu_page_roots=[0xa1, 0xa2, 0xa5, 0x8e])
# Qualified by decomp/mods/lib/menu/walkthroughs/shutter.py at page depth four.
X70_PAGE_SLOTS = [0xa1, 0xa2, 0xa5, 0x8e]


def table(occupied=(), size=188):
    roots = [0] * size
    for index in occupied:
        roots[index] = 0x1000 + index
    return roots


class MenuRootPlanTests(unittest.TestCase):
    def test_page_slots_are_the_qualified_roots_in_policy_order(self):
        slots, picker, fn_view = menu_roots.plan(table(), PROFILE)
        self.assertEqual(slots, [0xa1, 0xa2, 0xa5, 0x8e])
        self.assertEqual((picker, fn_view), (168, 166))

    def test_unlisted_empty_roots_are_never_page_slots(self):
        slots, _, _ = menu_roots.plan(table(), PROFILE)
        for unqualified in (0x38, 0x47, 0x48, 0xaf):
            self.assertNotIn(unqualified, slots)

    def test_occupied_page_root_is_refused(self):
        with self.assertRaisesRegex(StockInputError, 'page root 0xa1 is occupied'):
            menu_roots.plan(table(occupied=[0xa1]), PROFILE)

    def test_page_root_below_the_cursor_floor_is_refused(self):
        with self.assertRaisesRegex(StockInputError, 'page root 0x36 is below'):
            menu_roots.plan(table(), dict(PROFILE, menu_page_roots=[0xa1, 0x36]))

    def test_page_root_reserved_for_fn_view_or_picker_is_refused(self):
        for reserved in (166, 168):
            with self.assertRaisesRegex(StockInputError, 'reserved for the Fn view or picker'):
                menu_roots.plan(table(), dict(PROFILE, menu_page_roots=[0xa1, reserved]))

    def test_repeated_page_root_is_refused(self):
        with self.assertRaisesRegex(StockInputError, 'repeat'):
            menu_roots.plan(table(), dict(PROFILE, menu_page_roots=[0xa1, 0xa1]))

    def test_missing_fields_are_named(self):
        profile = dict(fn_view_root=166)
        with self.assertRaisesRegex(StockInputError, 'picker_root, menu_page_roots'):
            menu_roots.plan(table(), profile)

    def test_occupied_picker_or_fn_view_root_is_refused(self):
        with self.assertRaisesRegex(StockInputError, 'picker_root must name a verified empty menu root'):
            menu_roots.plan(table(occupied=[168]), PROFILE)
        with self.assertRaisesRegex(StockInputError, 'fn_view_root must name a verified empty menu root'):
            menu_roots.plan(table(occupied=[166]), PROFILE)

    def test_picker_equal_to_fn_view_is_refused(self):
        with self.assertRaisesRegex(StockInputError, 'must differ'):
            menu_roots.plan(table(), dict(PROFILE, picker_root=166))

    def test_out_of_range_page_root_is_refused(self):
        with self.assertRaisesRegex(StockInputError, 'page root out of range: 500'):
            menu_roots.plan(table(), dict(PROFILE, menu_page_roots=[500]))

    def test_empty_page_root_list_is_refused(self):
        with self.assertRaisesRegex(StockInputError, 'No menu root id is qualified'):
            menu_roots.plan(table(), dict(PROFILE, menu_page_roots=[]))

    def test_header_names_picker_root_and_page_slots(self):
        text = menu_roots.header([0xa1, 0x38], 0x9c, 0xa8,
                                 dict(setting=0x19a, name=0xc60, description=0x3fb))
        self.assertIn('#define X70_MENU_PICKER_ROOT 0x9cu\n', text)
        self.assertIn('#define X70_MENU_PICKER_ROOT_SOURCE 0xa8u\n', text)
        self.assertIn('#define X70_MENU_FILM_SETTING 0x19au\n', text)
        self.assertIn('#define X70_MENU_FILM_NAME_TEMPLATE 0xc60u\n', text)
        self.assertIn('#define X70_MENU_FILM_DESCRIPTION_TEMPLATE 0x3fbu\n', text)

    def test_reserved_page_root_must_be_approved(self):
        profile = dict(PROFILE, reserved_page_root=dict(symbol='shape_item', root=144))
        with self.assertRaisesRegex(StockInputError, 'Reserved page root'):
            menu_roots.plan(table(), profile)
        text = menu_roots.header([161, 162, 165, 144], 168, 168,
                                 dict(setting=0x19a, name=0xc60, description=0x3fb),
                                 profile['reserved_page_root'])
        self.assertIn('#define X70_MENU_PAGE_RESERVED_ROOT 0x90u\n', text)
        self.assertIn('#define X70_MENU_PAGE_RESERVED_SYMBOL shape_item\n', text)


class MenuRootFirmwareTests(unittest.TestCase):
    def test_x70_page_slots_come_from_the_located_stock_root_table(self):
        firmware = StockInputs('x70-110')
        slots, picker, fn_view = menu_roots.plan(firmware.graph.roots, firmware.menu_roots)
        self.assertEqual(slots, X70_PAGE_SLOTS)
        self.assertEqual((picker, fn_view), (0xa8, 0xa6))

    def test_xe2s_leases_a_located_fourth_page_root(self):
        firmware = StockInputs('xe2s-111')
        page_slots, picker, fn_view = menu_roots.plan(firmware.graph.roots, firmware.menu_roots)
        # Root 142 is the empty FUNC_CCDRAW function view the X70 leases at page
        # depth four; menu_layout.roots lists it among the located page roots.
        self.assertEqual(page_slots, [0xa1, 0xa2, 0xa5, 0x8e])
        self.assertEqual(firmware.menu_roots['qualified_page_roots'].count(0x8e), 1)
        self.assertEqual((picker, fn_view), (0xa8, 0xa6))

    def test_xe2_leases_keep_the_three_checked_roots(self):
        firmware = StockInputs('xe2-411')
        page_slots, picker, fn_view = menu_roots.plan(firmware.graph.roots, firmware.menu_roots)
        self.assertEqual(page_slots, [161, 162, 165, 144])
        self.assertEqual(firmware.menu_roots['reserved_page_root'], dict(symbol='shape_item', root=144))
        self.assertEqual((picker, fn_view), (168, 166))

    def test_xe2_policy_refuses_changed_stock_root_bytes(self):
        firmware = StockInputs('xe2-411')
        address = firmware.fact('menu_tree')['roots_address']
        read = firmware.read
        def changed(start, size):
            data = bytearray(read(start, size))
            if start == address:
                data[0] ^= 1
            return bytes(data)
        with patch.object(firmware, 'read', side_effect=changed):
            with self.assertRaisesRegex(StockInputError, 'root table bytes changed'):
                _ = firmware.menu_roots

    def test_xt1_reservations_use_its_checked_empty_root_table(self):
        firmware = StockInputs('xt1-552')
        page_slots, picker, fn_view = menu_roots.plan(firmware.graph.roots, firmware.menu_roots)
        self.assertEqual((picker, fn_view), (0x41, 0x39))
        self.assertEqual(page_slots, [0xa1])
        self.assertEqual(firmware.profile['firmware_id'], 'xt1-552')
        self.assertEqual(firmware.profile['firmware_sha256'], firmware.entry['source']['sha256'])

    def test_root_policy_refuses_changed_stock_table(self):
        firmware = StockInputs('xt1-552')
        read = firmware.read
        def changed(address, size):
            data = bytearray(read(address, size))
            if address == 0x00ae8444:
                data[0] ^= 1
            return bytes(data)
        with patch.object(firmware, 'read', side_effect=changed):
            with self.assertRaisesRegex(StockInputError, 'root table bytes changed'):
                _ = firmware.menu_roots


if __name__ == '__main__':
    unittest.main()
