"""Target choices keep target identities and refuse absent source contracts."""
from pathlib import Path
from types import SimpleNamespace
import struct
import unittest
from unittest.mock import patch

from decomp.mods.lib.resources import stock_choices
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs,StockInputError


class TargetInputs(unittest.TestCase):
    def test_recorded_setting_names_need_no_symbol_map_or_mapped_firmware(self):
        with patch('decomp.mods.lib.resources.stock_choice_inputs.mod_port.load_target',
                   side_effect=AssertionError('unexpected symbol map load')), \
             patch('decomp.mods.lib.resources.stock_choice_inputs.registry.mapped_manifest',
                   side_effect=AssertionError('unexpected firmware mapping')):
            target = StockInputs('x70-110')
            self.assertEqual(target.setting_names[0x3c], 'UI_SETP_FORMAT')

    def test_matching_symbol_lookup_needs_no_expanded_port_map(self):
        from decomp.tools import mod_port
        expected = mod_port.mod.build.read_symbols('app')['menu_cursor']
        with patch('decomp.mods.lib.resources.stock_choice_inputs.mod_port.load_target',
                   side_effect=AssertionError('unexpected port map expansion')), \
             patch('decomp.mods.lib.resources.stock_choice_inputs.registry.mapped_manifest',
                   side_effect=AssertionError('unexpected firmware mapping')):
            target = StockInputs('x70-110')
            self.assertEqual(target.symbol('menu_cursor'), expected)

    def test_matching_rows_keep_the_checked_port_metadata(self):
        from decomp.tools import mod_port
        expected_target, _, expected_rows, _ = mod_port.load_target('x70-110')
        target = StockInputs('x70-110')
        self.assertEqual(target.target, expected_target)
        for name in ('menu_cursor', 'ui_backup_copy_profile_settings', 'ui_name_ui_setup_id'):
            with self.subTest(symbol=name):
                self.assertEqual(target.rows[name], expected_rows[name])

    def test_verified_target_graph_is_not_the_reference_graph(self):
        source=StockInputs('x70-110');target=StockInputs('xe2s-111')
        self.assertNotEqual(source.fact('menu_tree')['roots_address'],target.fact('menu_tree')['roots_address'])
        self.assertEqual(target.graph.roots[0],target.fact('menu_tree')['nodes']['0']['address'])
        self.assertNotEqual(target.graph.roots[0],source.graph.roots[0])

    def test_a_notch_names_its_catalog_position_by_firmware_key(self):
        from fujimod.emulator.catalog import resolve_firmware
        cases = {
            ('xt10-131', 'auto_mode_selector_lever'): ['AUTO', 'manual'],
            ('xt10-131', 'focus_mode_selector'): ['S', 'C', 'M'],
            ('x70-110', 'auto_mode_selector_lever'): ['AUTO', 'manual'],
            ('x70-110', 'aperture_ring'): [
                'A', '16', 'F14', 'F13', '11', 'F10', 'F9', '8', 'F7.1', 'F6.4',
                '5.6', 'F5', 'F4.5', '4', 'F3.6', 'F3.2', '2.8'],
        }
        for (firmware, identifier), expected in cases.items():
            with self.subTest(firmware=firmware, control=identifier):
                target = StockInputs(firmware)
                positions = resolve_firmware(firmware)['physical_controls']['controls'][identifier]['positions']
                self.assertEqual([positions[target.catalog_position(identifier, notch)]['id']
                                  for notch in range(len(expected))], expected)

    def test_mapped_reads_load_only_the_first_section_covering_the_range(self):
        import tempfile
        from decomp.mods.lib.resources import stock_choice_inputs
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory)
            (root/'first.bin').write_bytes(b'first')
            (root/'overlay.bin').write_bytes(b'other')
            sections=[
                {'address':0x1000,'size':5,'file':'missing.bin'},
                {'address':0x2000,'size':5,'file':'first.bin'},
                {'address':0x2000,'size':5,'file':'overlay.bin'},
            ]
            target=StockInputs.__new__(StockInputs)
            target.entry=object()
            with patch.object(stock_choice_inputs.registry,'ROOT',root), \
                 patch.object(stock_choice_inputs.registry,'mapped_manifest',
                              return_value={'sections':sections}):
                self.assertEqual(target.read(0x2001,3),b'irs')
                self.assertEqual(target.read(0x2000,1),b'f')
                self.assertEqual(set(target._span_data),{'first.bin'})
                with self.assertRaisesRegex(StockInputError,'Unmapped stock choice input'):
                    target.read(0x2004,2)
                prewarmed=StockInputs.__new__(StockInputs)
                prewarmed.entry=object()
                prewarmed_sections=sections[1:]
                with patch.object(stock_choice_inputs.registry,'mapped_manifest',
                                  return_value={'sections':prewarmed_sections}):
                    self.assertEqual(prewarmed.spans,
                                     [(0x2000,b'first'),(0x2000,b'other')])
                    self.assertEqual(prewarmed.read(0x2000,1),b'f')

            (root/'truncated.bin').write_bytes(b'f')
            target=StockInputs.__new__(StockInputs)
            target.entry=object()
            with patch.object(stock_choice_inputs.registry,'ROOT',root), \
                 patch.object(stock_choice_inputs.registry,'mapped_manifest',
                              return_value={'sections':[{'address':0x3000,'size':5,
                                                         'file':'truncated.bin'}]}):
                with self.assertRaisesRegex(StockInputError,'Unmapped stock choice input'):
                    target.read(0x3000,2)

    def test_missing_setting_names_and_symbols_have_no_reference_fallback(self):
        target=StockInputs('xe2s-111')
        target.document['facts'].pop('menu_setting_names',None)
        target.rows.pop('ui_name_ui_setup_id',None)
        with self.assertRaisesRegex(StockInputError,'eligible stock choice symbol unavailable'):
            _=target.setting_names

    def test_located_names_preserve_both_stock_setting_prefixes(self):
        target=StockInputs.__new__(StockInputs)
        names={'UI_SETP_NONE':0,'UI_SETP_MOVIE':71,'UI_SET_LAST_READ_FULLPATH':836}
        target.document={'facts':{'menu_setting_names':dict(value=names,locator='menu_data.setting_names')}}
        self.assertEqual(target.setting_names,{0:'UI_SETP_NONE',71:'UI_SETP_MOVIE',836:'UI_SET_LAST_READ_FULLPATH'})

    def test_xe4_locator_refusal_keeps_eligible_symbol_fallback(self):
        target=StockInputs.__new__(StockInputs)
        target.firmware_id='xe4-201'
        target.document={'facts': {}}
        target.symbol=lambda name: 123
        with patch('tools.bringup.locators.corpus.Corpus', return_value=object()), \
             patch('tools.bringup.locators.ui_setting_names.locate', side_effect=ValueError('not found')), \
             patch('tools.discover_controls.names_from_switch', return_value={7:'UI_SETP_FOO'}) as fallback:
            self.assertEqual(target.setting_names, {7:'UI_SETP_FOO'})
            fallback.assert_called_once_with(target, 123)

    def test_sibling_setting_names_keep_eligible_symbol_fallback(self):
        for fid in ('xt3-511', 'xt30-201', 'xpro3-200'):
            target=StockInputs.__new__(StockInputs)
            target.firmware_id=fid
            target.document={'facts': {}}
            target.symbol=lambda name: 123
            with self.subTest(fid=fid), \
                 patch('tools.bringup.locators.ui_setting_names.locate', side_effect=AssertionError('wrong locator')), \
                 patch('tools.discover_controls.names_from_switch', return_value={7:'UI_SETP_FOO'}):
                self.assertEqual(target.setting_names, {7:'UI_SETP_FOO'})

    def test_xe2_curated_iso_omits_only_the_proven_permanently_hidden_key(self):
        discovered=next(a for a in stock_choices.catalog('xe2-411') if a['id']=='iso')
        curated=next(a for a in stock_choices.curated('xe2-411') if a['id']=='iso')
        self.assertIn(27,[v['key'] for v in discovered['values']])
        self.assertEqual([v for v in discovered['values'] if v['key']!=27],curated['values'])
        self.assertEqual(curated['excluded_keys'],[27])
        self.assertTrue({100,12800,25600}<={v['number'] for v in curated['values'] if v['number']is not None})
        self.assertIn(27,[v['key'] for v in discovered['values']])

    def test_permanent_hidden_choice_proof_rejects_changed_firmware_instructions(self):
        target=StockInputs('xe2-411')
        read=target.read
        def altered(address,size):
            raw=read(address,size)
            return bytes([raw[0]^1])+raw[1:] if address==0x10a1430 else raw
        with patch.object(target,'read',side_effect=altered):
            with self.assertRaisesRegex(StockInputError,'iso_51200_hidden'):
                _=target.profile

    def test_xe2_flash_menu_key7_maps_to_an_available_internal_value(self):
        source=StockInputs('xe2-411')
        proof=source.profile['proofs']['flash_value_mapping']
        mapping=source.read(int(proof['address'],0),proof['size'])
        internal=struct.unpack_from('<4I',mapping,7*16)[2]
        self.assertEqual(internal,8)
        proof=source.profile['proofs']['flash_mode_flags']
        flags=source.read(int(proof['address'],0),proof['size'])
        rows=[struct.unpack_from('<24I',flags,offset) for offset in range(0,len(flags),96)]
        mapped=next(row for row in rows if row[0]==internal)
        self.assertTrue(any(1<=flag<=4 for flag in mapped[1:]))
        external=next(row for row in rows if row[0]==7)
        self.assertEqual(external,(7,)+(0,)*23)
        discovered=next(a for a in stock_choices.catalog('xe2-411') if a['id']=='flash')
        curated=next(a for a in stock_choices.curated('xe2-411') if a['id']=='flash')
        self.assertEqual(curated['values'],discovered['values'])
        self.assertEqual(len(curated['values']),10)
        self.assertIn(7,[v['key'] for v in curated['values']])
        self.assertNotIn('UI_SETP_FLASH',source.profile['permanently_hidden_choices'])

    def test_filtered_menu_action_uses_a_matching_fixed_runtime_table(self):
        import importlib.util
        import re
        import tempfile
        component=Path(__file__).resolve().parents[1]
        spec=importlib.util.spec_from_file_location('qfn_filtered_generate',component/'qfn-stock/generate.py')
        generator=importlib.util.module_from_spec(spec);spec.loader.exec_module(generator)
        with tempfile.TemporaryDirectory() as directory:
            out=Path(directory)
            generator.generate(out,'xe2-411')
            code=(out/'stock_catalog.c').read_text()
        table=code.split('static const struct qfn_stock_value values_iso[] = {',1)[1].split('};',1)[0]
        keys=[int(key,16) for key in re.findall(r'^\s*\{(0x[0-9a-f]+),',table,re.M)]
        iso=next(a for a in stock_choices.curated('xe2-411') if a['id']=='iso')
        self.assertEqual(keys,[v['key'] for v in iso['values']])
        self.assertIn('0x1d7, 23, values_iso, qfn_stock_iso_current, qfn_stock_apply, 0, 0',code)

    def test_named_target_settings_choices_and_artwork_survive_generation(self):
        memory={}
        def put(address,values):
            raw=struct.pack('<'+'I'*len(values),*values)
            memory.update((address+i,byte) for i,byte in enumerate(raw))
        def read(address,size):return bytes(memory[address+i] for i in range(size))
        end=stock_choices.discover.MENU_END
        put(0x3000,[0,0,5,0,0,0,0x3100,0])
        put(0x3100,[7,0x3200,end,0])
        put(0x3200,[0,4,901,0,0,0,0x3300,0x3400])
        put(0x3300,[11,0,12,0,end,0])
        put(0x3400,[0xff001234,0xff005678,*([0]*6),0xff009abc,0xff00def0,*([0]*6)])
        put(0x2000+901*4,[0])
        graph=SimpleNamespace(nodes={0x4000:dict(setting=901,kind=4,rows=[
            dict(key=11,child=0,record=(101,102)),dict(key=12,child=0,record=(103,104))])},incoming={})
        target=SimpleNamespace(firmware_id='different',setting_names={901:'UI_SETP_ISO'},graph=graph,
            supplementary={'last_id':199},profile=dict(literal_limit=0x2000000,text_overrides={}),
            document={'facts':{'menu_symbol_tables':{'value':{'code_base':0x2000}}}},
            symbol=lambda name:0x3000 if name=='ui_qfn_catalog_node' else None,
            native_node=lambda address:struct.unpack('<8I',read(address,32)),
            read=read,word=lambda address:int.from_bytes(read(address,4),'little'),
            controls=lambda:{'controls':[]},physical_positions=lambda:[],
            fact=lambda name:{'menu_tree':{'descriptor':{'size':36, 'record_bytes':32}}}[name])
        with patch.object(stock_choices,'inputs',return_value=target),patch.object(stock_choices,'policy',return_value=({},[],{},{},[])):
            actions=stock_choices.catalog('different')
        self.addCleanup(stock_choices.catalog.cache_clear)
        self.assertEqual(len(actions),1)
        action=actions[0]
        self.assertEqual((action['setting'],action['id']),(901,'iso'))
        self.assertEqual([v['key'] for v in action['values']],[11,12])
        self.assertEqual([v['caption'] for v in action['values']],[102,104])
        self.assertEqual([(v['primary'],v['secondary']) for v in action['values']],
                         [(0xff001234,0xff005678),(0xff009abc,0xff00def0)])


if __name__=='__main__':unittest.main()
