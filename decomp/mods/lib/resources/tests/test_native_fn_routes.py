"""Both native Fn paths agree with declared ownership, without ABI aliases."""
from pathlib import Path
import json
import struct
import unittest

from decomp.mods.lib.resources import stock_choices
from decomp.mods.lib.resources import stock_assignment_catalog as assignments
from tools.emulator.prepare.harness import FirmwareHarness
from emulator.boards.boot_profile import resolve_boot
from tools.bringup.emulator_target import RECIPES


class NativeFnRoutes(unittest.TestCase):
    def test_every_assignment_matches_stock_execution_on_each_body(self):
        evidence=[]
        # The X-T10 DRIVE case reads its variant word at frame_policy+0xd1fc
        # (literal 0xcde6c0 + 0xfc at 0x109526c), not at +0xe344.
        for target,request_value,selector,variant_offset in [('x70-110',4,0xcbd798,0xe344),
                ('xe2s-111',0,0xcdd790,0xe344),('xt10-131',0,0xcdd6b0,0xd1fc)]:
            firmware=stock_choices.inputs(target)
            profile=resolve_boot(target,configuration_id=RECIPES[target].configuration_id, overlays=RECIPES[target].overlays)
            node=firmware.native_node(firmware.symbol('ui_qfn_fn_assignment_node'))
            table=firmware.fact('menu_symbol_tables')['code'][str(node[2])]
            rows=stock_choices.rows(firmware,node)
            expected=assignments.fn_routes(firmware)
            observed={row['key']:set()for row in rows}
            secondary=firmware.profile['fn_dispatchers'][1]['dispatcher']
            entry,_=assignments.function_reference(firmware,secondary)
            for mode,variant in [(0x20,2),(0x20,1),(0x21,8),(0x21,1)]:
                h=FirmwareHarness(profile=profile,
                    sections=tuple(section['name']for section in profile.manifest['sections']if section['name']!='boot'),
                    ram_fixture=((firmware.symbol('ui_input_settings'),struct.pack('<I',mode)),
                        (firmware.symbol('frame_policy')+variant_offset,struct.pack('<I',variant)),(selector,b'\0')),
                    fetch_guard=True)
                try:
                    operation=[0];requested=[]
                    h.stub(firmware.symbol('ui_map_direction_notification_code'),node[2],
                        label='Explicit native Fn selector-to-setting boundary')
                    h.stub(firmware.symbol('ui_setting_get_current_profile_value_forward'),lambda call:operation[0],
                        label='Explicit saved Fn operation for isolated routing')
                    h.stub(firmware.symbol('ui_request_execution1f_kind1_value'),
                        lambda call:requested.append(call.arg(0))or 0,
                        label='Explicit primary Fn menu request sink')
                    def execution(call):
                        self.assertEqual(call.arg(0),0x21)
                        self.assertEqual(call.arg(2),request_value)
                        self.assertEqual((call.arg(3),call.arg(4)),(0,0))
                        requested.append(call.arg(1));return 0
                    h.stub(firmware.symbol('ui_set_execution'),execution,
                        label='Explicit execution sink; native secondary request helper still executes')
                    for row in rows:
                        key=row['key'];operation[0]=firmware.word(table['address']+key*16)
                        requested.clear()
                        for address,args in [(firmware.symbol('ui_apply_selected_record_color_effect'),()),(entry,(operation[0],))]:
                            result=h.call(address,args,max_instructions=3000,record_stores=True)
                            self.assertTrue(result['returned'],result['failure']);self.assertIsNone(result['failure'])
                            self.assertEqual(result['patches'],[]);self.assertEqual(result['data_overrides'],[])
                            evidence.append(dict(target=target,key=key,operation=operation[0],mode=mode,
                                variant=variant,entry=hex(address),call=result))
                        observed[key].update(root for root in requested
                            if root<len(firmware.graph.roots)and firmware.graph.roots[root])
                finally:h.board.close()
            with self.subTest(target=target):self.assertEqual(observed,expected)
        out=Path('decomp/mods/lib/resources/out/tests/native-fn-routes');out.mkdir(parents=True,exist_ok=True)
        (out/'routes.json').write_text(json.dumps(evidence,indent=2)+'\n')

    def test_pinned_functions_reject_missing_proofs_changed_bytes_and_escaping_ranges(self):
        firmware=stock_choices.inputs('xe2s-111')
        reference=firmware.profile['fn_dispatchers'][1]['dispatcher']
        self.assertEqual(assignments.function_reference(firmware,reference)[0],0x1098b50)
        for changed in [dict(reference,proof='missing'),dict(reference,ranges=[[0x1098b50,0x1098c94]]),
                        dict(reference,ranges=[[0x1098b51,0x1098c90]]),dict(reference,hidden=True)]:
            with self.subTest(reference=changed),self.assertRaises(stock_choices.StockInputError):
                assignments.function_reference(firmware,changed)
        class Changed:
            def __getattr__(self,name):return getattr(firmware,name)
            def read(self,address,size):return bytes(size)
        with self.assertRaisesRegex(stock_choices.StockInputError,'instruction proof changed'):
            assignments.function_reference(Changed(),reference)


if __name__=='__main__':unittest.main()
