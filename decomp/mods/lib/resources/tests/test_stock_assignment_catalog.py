"""Native assignment ownership, including both real ARM Fn popup dispatchers."""
import json
from pathlib import Path
import unittest

LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.resources import stock_choices
from decomp.mods.lib.resources import stock_assignment_catalog as assignments
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture


class AssignmentCatalogTests(unittest.TestCase):
    def test_surface_admission_uses_each_stock_catalog_and_retains_physical_domains(self):
        firmware = stock_choices.inputs('x70-110')
        actions = {action['id']:action for action in stock_choices.curated('x70-110')}
        for name in ('iso','white_balance','film_simulation','pixel','quality','shutter_type'):
            with self.subTest(action=name):
                self.assertEqual(assignments.added_surfaces(firmware,actions[name]),set())
        for name in ('shutter_speed','aperture','focus_mode','exposure_compensation'):
            with self.subTest(action=name):
                self.assertEqual(assignments.added_surfaces(firmware,actions[name]),{'q','fn'})
        self.assertEqual(assignments.added_surfaces(firmware,actions['highlight']),{'fn'})
        self.assertEqual(assignments.added_surfaces(firmware,actions['mf_assist_and_peaking']),{'fn'})
        self.assertEqual(assignments.added_surfaces(firmware,actions['drive']),{'q','fn'})

    def test_fn_routes_match_both_real_stock_dispatchers_for_every_assignment(self):
        firmware = stock_choices.inputs('x70-110')
        fixture = NativeFixture()
        node = firmware.native_node(firmware.symbol('ui_qfn_fn_assignment_node'))
        table = firmware.fact('menu_symbol_tables')['code'][str(node[2])]
        operation, requested = [0], []
        fixture.h.stub(firmware.symbol('ui_map_direction_notification_code'),lambda call:node[2],
            label='Explicit native Fn selector-to-setting boundary')
        fixture.h.stub(firmware.symbol('ui_setting_get_current_profile_value_forward'),lambda call:operation[0],
            label='Explicit saved Fn operation for isolated routing')
        for name in ('ui_request_execution1f_kind1_value','ui_request_execution_21_with_value'):
            fixture.h.stub(firmware.symbol(name),lambda call:requested.append(call.arg(0)) or 0,
                label='Explicit native menu request sink: '+name)
        expected = assignments.fn_routes(firmware)
        for row in stock_choices.rows(firmware,node):
            key = row['key']
            operation[0] = fixture.call(firmware.symbol('uicom_map_setting_code'),(node[2],key,0,1))
            self.assertEqual(operation[0],firmware.word(table['address']+key*16))
            observed = set()
            for mode,variant in ((0x20,2),(0x20,1),(0x21,8),(0x21,1)):
                # Explicit isolated stock state; these are not a boot or device policy.
                fixture.put(firmware.symbol('ui_input_settings'),mode)
                fixture.put(firmware.symbol('frame_policy')+0xe344,variant)
                requested.clear()
                fixture.call(firmware.symbol('ui_apply_selected_record_color_effect'))
                fixture.call(firmware.symbol('ui_submit_record_profile_selection'),(operation[0],))
                observed.update(root for root in requested
                    if root<len(firmware.graph.roots) and firmware.graph.roots[root])
            with self.subTest(assignment=key,operation=operation[0]):
                self.assertEqual(expected[key],observed)

    def test_an_unrecognized_dispatch_shape_fails_instead_of_assuming_stock_coverage(self):
        firmware = stock_choices.inputs('x70-110')
        name = 'ui_apply_selected_record_color_effect'
        addresses = [address for start,stop in json.loads(firmware.rows[name]['other_ranges'])
                     for address in range(start,stop,4) if firmware.word(address)==0x979ff100]
        class Changed:
            def __getattr__(self,name):return getattr(firmware,name)
            def word(self,address):return 0 if address in addresses else firmware.word(address)
        with self.assertRaisesRegex(stock_choices.StockInputError,'bounded operation switch'):
            assignments.fn_routes(Changed())


if __name__=='__main__':unittest.main()
