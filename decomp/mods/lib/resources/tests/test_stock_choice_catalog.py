"""Discovery policy covers stock popup candidates and physical position sets."""
from pathlib import Path
import sys
import subprocess
import unittest

from decomp.mods.lib.resources import stock_choices


class StockChoiceCatalogTests(unittest.TestCase):
    def test_target_asset_receipt_tracks_imported_generator_source(self):
        import hashlib
        import importlib.util
        import json
        import tempfile

        component = Path(__file__).resolve().parents[1]
        script = component / 'qfn-stock-menu' / 'generate.py'
        spec = importlib.util.spec_from_file_location('qfn_stock_menu_generate', script)
        generator = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(generator)
        source = component / 'qfn-stock' / 'generate.py'
        repository = Path(__file__).resolve().parents[5]
        with tempfile.TemporaryDirectory() as temporary:
            receipt = Path(temporary) / 'inputs.json'
            receipt.write_text('{}\n')
            generator.record_generator_source(receipt)
            inputs = json.loads(receipt.read_text())

        self.assertEqual(inputs[str(source.relative_to(repository))],
                         hashlib.sha256(source.read_bytes()).hexdigest())

    def test_package_import_resolves_its_sibling_without_caller_path_setup(self):
        root = Path(__file__).resolve().parents[5]
        result = subprocess.run(
            [sys.executable, '-I', '-c',
             'import sys; sys.path.insert(0, sys.argv[1]); '
             'from decomp.mods.lib.resources.stock_choices import inputs', str(root)],
            cwd=root, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_action_and_qfn_menu_outputs_keep_their_own_objects(self):
        import importlib.util
        import re
        import tempfile
        component = Path(__file__).resolve().parents[1]
        spec = importlib.util.spec_from_file_location('qfn_stock_generate', component/'qfn-stock/generate.py')
        generator = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(generator)
        expected = {action['id'] for action in stock_choices.curated('x70-110')}
        build = component/'out/tests/curated-generation'
        build.mkdir(parents=True,exist_ok=True)
        with tempfile.TemporaryDirectory(dir=build) as temporary:
            action_out = Path(temporary)/'actions'
            menu_out = Path(temporary)/'menu'
            generator.generate(action_out,'x70-110')
            generator.generate_menu(menu_out,'x70-110')
            action_code = (action_out/'stock_catalog.c').read_text()
            menu_code = (menu_out/'stock_menu_catalog.c').read_text()
            selection = (action_out/'qfn_stock_selection.generated.h').read_text()
        action_ids = {action['id'] for action in stock_choices.curated('x70-110')
                      if action['source'] != 'menu'}
        self.assertEqual(set(re.findall(r'struct qfn_stock_value values_(\w+)\[\]',action_code)),
                         action_ids)
        self.assertNotIn('X70_MENU_ITEM(',action_code)
        self.assertNotIn('adapter_',action_code)
        self.assertNotIn('X70_QFN_ACTION(',action_code)
        patterns = (
            r'X70_MENU_ITEM\(qfn_stock_(\w+),\s*\w+\)',
            r'struct x70_menu_record records_(\w+)\[',
            r'struct x70_qfn_menu_binding adapter_(\w+);',
            r'X70_TEXT_RESOURCE\(label_(\w+)\)',
            r'X70_QFN_ACTION_METADATA\(\w+, qfn_stock_(\w+), \d\)',
            r'\{&adapter_(\w+), &qfn_stock_\w+, ',
        )
        for pattern in patterns:
            with self.subTest(pattern=pattern):
                self.assertEqual(set(re.findall(pattern,menu_code)),expected)
        # Fn's list names a DRIVE row from its stock choice: stock's own
        # caption there is an icon alone.
        self.assertRegex(menu_code, r'\{&adapter_drive, .*, 1\},\n')     # the last field is stock_choice
        self.assertRegex(selection, r'FM_QFN_STOCK_TELECONVERTER 0x14u')
        # This checks source emission, before link-time garbage collection.
        for action in stock_choices.catalog('x70-110'):
            if action['id'] not in expected:
                self.assertNotIn('X70_QFN_ACTION_METADATA('+action['identifier']+',',menu_code)

    def test_curated_value_actions_match_the_owner_list_without_reducing_discovery(self):
        expected = {
            'exposure_compensation','shutter_speed','aperture','iso','photometrymode',
            'film_simulation','white_balance','wb_kelvin','wb_tuning_r','wb_tuning_b','drange',
            'highlight','shadow','stillcolor','sharpness','nr','pixel','quality','focus_mode',
            'af_mode','facedetect','mf_assist_and_peaking','drive',
            'rec_adv_mode_filter','selftimer','shutter_type','teleconverter','flash','flash_com'}
        actions = stock_choices.curated('x70-110')
        self.assertEqual({action['id'] for action in actions},expected)
        # Mods declare their own actions; the list names stock ones only.
        self.assertEqual(stock_choices.curated_names()['mod'],[])
        bindings = Path(__file__).resolve().parents[1] / 'bindings'
        self.assertFalse((bindings/'ring_legacy_actions.def').exists())
        self.assertFalse((bindings/'xpp_legacy_actions.def').exists())
        internal = {action['id'] for action in stock_choices.catalog('x70-110')}
        self.assertTrue(expected < internal)
        self.assertTrue({'interval_times','lcd_custom_base','continuous_fps','mic_level'} <= internal)

    def test_iso_auto_field_group_is_not_an_independent_profile_selector(self):
        for target, setting in (('xe2s-111',479),('x70-110',481)):
            with self.subTest(target=target):
                firmware = stock_choices.inputs(target)
                action = next(a for a in stock_choices.catalog(target) if a['id']=='isoauto_set')
                self.assertEqual(action['setting'],setting)
                self.assertEqual([firmware.setting_names[field] for field in action['fields']],
                    ['UI_SETP_ISOAUTO_SET_BASE','UI_SETP_ISOAUTO_SET_MAX','UI_SETP_ISOAUTO_SET_LOWSPD_SHUT'])
                self.assertNotIn('isoauto_set',{a['id'] for a in stock_choices.curated(target)})
                actions = {a['id']:a for a in stock_choices.curated(target)}
                # Follow-up tuning menus do not turn ISO or WB values into
                # field groups. Their original selectable sets stay complete.
                self.assertEqual([v['key'] for v in actions['iso']['values']],
                    [27,26,25]+list(range(23,6,-1))+[0,28,29,30])
                self.assertIn('white_balance',actions)
                self.assertIn('wb_kelvin',actions)

    def test_xe2_physical_actions_keep_every_observed_position(self):
        expected = {'xe2-411': (13, 15, 3), 'xe2s-111': (19, 15, 3)}
        identifiers = ('exposure_compensation', 'shutter_speed', 'focus_mode')
        for target, counts in expected.items():
            with self.subTest(target=target):
                actions = {action['id']: action for action in stock_choices.curated(target)}
                self.assertEqual(tuple(len(actions[name]['values']) for name in identifiers), counts)
                firmware = stock_choices.inputs(target)
                controls = {control['id']: control for control in firmware.controls()['controls']}
                for name in identifiers:
                    action = actions[name]
                    control = controls[action['control']]
                    self.assertEqual({v['flag'] for v in action['values']},
                                     {notch['key'] for notch in control['notches']})

    def test_full_drive_contains_only_native_categories(self):
        for target in ('x70-110', 'xe2-411', 'xe2s-111'):
            with self.subTest(target=target):
                firmware = stock_choices.inputs(target)
                action = next(action for action in stock_choices.curated(target) if action['id']=='drive')
                node = max((node for node in firmware.graph.nodes.values()
                            if node['setting']==action['setting']),key=lambda node:len(node['rows']))
                keys = [key for row in node['rows'] for key in
                        ([row['key']<<16 | child['key'] for child in firmware.graph.nodes[row['child']]['rows']]
                         if firmware.setting_names[firmware.graph.nodes[row['child']]['setting']] in firmware.profile['drive_variants']
                         else [row['key']])]
                self.assertEqual([value['key'] for value in action['values']],keys)
                self.assertEqual(keys,[0,1,7,8,6,9,5,15<<16,15<<16|1,13])
                self.assertNotIn('stills_movie',{a['id'] for a in stock_choices.catalog(target)})
                self.assertEqual(action['ordering'],'CYCLIC')

    def test_curated_policy_rejects_duplicates_unknown_names_and_malformed_lines(self):
        from types import SimpleNamespace
        from unittest.mock import patch
        for text in ('CURATED_STOCK(ISO)\nCURATED_STOCK(ISO)',
                     'CURATED_STOCK(ISO)\nCURATED_MOD(ISO)','CURATED_STOCK(UNKNOWN)',
                     'CURATED_STOCK(ISO', 'UNKNOWN(ISO)'):
            with self.subTest(text=text),patch.object(stock_choices,'CURATION',
                    SimpleNamespace(read_text=lambda:text)),self.assertRaises(stock_choices.StockInputError):
                stock_choices.curated('x70-110')

    def test_every_finite_popup_setting_is_enrolled_or_explicitly_excluded(self):
        graph=stock_choices.menu_graph('x70-110')
        firmware=stock_choices.discover.Firmware('x70-110')
        names=stock_choices.discover.names_from_switch(firmware,firmware.symbol('ui_name_ui_setup_id'))
        excluded,prefixes,_,_,_=stock_choices.policy()
        expected=set()
        for node in graph.nodes.values():
            if (node['setting']==5 or len(node['rows'])<2
                    or node['kind']!=4 and any(row['child'] for row in node['rows'])):
                continue
            name=names[node['setting']]
            if name not in excluded and not any(name.startswith(prefix) for prefix,_ in prefixes):
                expected.add(node['setting'])
        actions=stock_choices.catalog('x70-110')
        self.assertEqual({a['setting'] for a in actions if a['source']=='menu'},expected)
        self.assertEqual(len({a['id'] for a in actions}),len(actions))
        by_name={a['id']:a for a in actions}
        self.assertEqual(len(by_name['interval_times']['values']),999)
        self.assertTrue({'chroma','brightness','continuous_fps','adv_mode',
                         'mf_assist_and_peaking','blurring_correct_mode'} <= set(by_name))
        for action in actions:
            self.assertEqual(len({v['key'] for v in action['values']}),len(action['values']))

    def test_numeric_values_without_caption_records_use_the_native_display_column(self):
        actions = {action['id']:action for action in stock_choices.curated('x70-110')}
        for name in ('wb_kelvin','wb_tuning_r','wb_tuning_b'):
            for value in actions[name]['values']:
                with self.subTest(action=name,key=value['key']):
                    self.assertEqual(value['caption'],0)
                    self.assertIsNotNone(value['number'])
                    self.assertEqual(value['text'],str(value['number']))
        self.assertEqual(actions['wb_kelvin']['values'][0]['text'],'10000')
        self.assertEqual(actions['wb_tuning_r']['values'][-1]['text'],'-9')

    def test_shared_policy_names_are_known_in_the_reference_vocabulary(self):
        firmware=stock_choices.inputs('x70-110')
        excluded,_,renames,ordering,_=stock_choices.policy()
        names=set(firmware.setting_names.values())
        self.assertFalse((set(excluded)|set(renames))-names)
        actions={a['identifier'] for a in stock_choices.catalog('x70-110')}
        self.assertFalse({stock_choices._identifier(n) for n in ordering}-actions)

    def test_malformed_or_duplicate_policy_cannot_silently_drop_an_exclusion(self):
        from types import SimpleNamespace
        from unittest.mock import patch
        valid='STOCK_EXCLUDE(UI_SETP_RESET_CATEGORY, "Settings reset")'
        for text in ('STOCK_EXCLUDE(UI_SETP_RESET_CATEGORY)', 'UNKNOWN(A)', valid+'\n'+valid):
            with self.subTest(text=text), patch.object(stock_choices,'POLICY',
                    SimpleNamespace(read_text=lambda:text)), self.assertRaises(ValueError):
                stock_choices.policy()

    def test_numeric_quantities_and_named_cycles_have_distinct_defaults(self):
        self.assertTrue(stock_choices._numeric_order([-20,-10,0,10,20]))
        self.assertTrue(stock_choices._numeric_order([10000,9000,8000]))
        for values in ([0,1],[0,None,100],[0,1,1],[0,2,1]):
            self.assertFalse(stock_choices._numeric_order(values))
        actions={a['id']:a for a in stock_choices.catalog('x70-110')}
        self.assertEqual(actions['sharpness']['ordering'],'DIRECTIONAL')
        self.assertEqual(actions['white_balance']['ordering'],'CYCLIC')
        self.assertEqual(actions['iso']['ordering'],'DIRECTIONAL')
        self.assertEqual(actions['bkt_setting_2']['ordering'],'CYCLIC')

    def test_guides_require_every_curated_value_and_only_appended_q_displays(self):
        from tools.walkthroughs.__main__ import walkthroughs, execution_plan
        from decomp.mods.lib.resources.stock_assignment_catalog import added_surfaces
        guides = dict(walkthroughs(['lib-resources/qfn-stock-menu'],target='x70-110'))
        expected = set()
        for action in stock_choices.curated('x70-110'):
            prefix = 'lib-resources/qfn-stock-menu/choices/'+action['id']
            q = prefix+'_q'
            if action['id'] in ('flash', 'mf_assist_and_peaking', 'rec_adv_mode_filter'):
                value_names = [prefix+f'_value_{index+1:02}'
                               for index in range(len(action['values']))]
            else:
                value_base=prefix+'_values'
                value_names=[name for name in guides
                    if name==value_base or name.startswith(value_base+'_')]
                covered=set()
                for name in value_names:
                    suffix=name[len(value_base):].lstrip('_')
                    if not suffix:
                        covered.update(range(len(action['values'])))
                    else:
                        parts=[int(part) for part in suffix.split('_')]
                        if len(parts)==1:
                            first=(parts[0]-1)*6
                            stop=min(first+6,len(action['values']))
                        else:
                            first,stop=parts[0]-1,parts[1]
                        covered.update(range(first,stop))
                self.assertEqual(covered,set(range(len(action['values']))),action['id'])
            expected.update(value_names)
            with self.subTest(action=action['id']):
                if 'q' in added_surfaces(stock_choices.inputs('x70-110'),action):
                    expected.add(q)
                    first_values=value_names[0]
                    self.assertIs(guides[q].start_from,guides[first_values].function)
                    plan,chains = execution_plan(list(guides.items()),[q])
                    parents = ([] if guides[first_values].start_from is None else [
                        next(name for name, guide in guides.items()
                             if guide.function is guides[first_values].start_from)])
                    self.assertEqual([name for name,_ in plan],[*parents,first_values,q])
                    self.assertEqual([name for name,_ in chains[q]],[*parents,first_values])
            if action['id'] in ('mf_assist_and_peaking', 'rec_adv_mode_filter'):
                setup = ('mf_assist' if action['id'] == 'mf_assist_and_peaking'
                         else action['id']) + '_setup'
                expected.add('lib-resources/qfn-stock-menu/choices/'+setup)
                for name in value_names:
                    self.assertIs(guides[name].start_from,
                                  guides['lib-resources/qfn-stock-menu/choices/'+setup].function)
        expected.add('lib-resources/qfn-stock-menu/choices/mf_assist_setup')
        prepared = 'lib-resources/qfn-stock-menu/choices/mf_assist_setup'
        split = 'lib-resources/qfn-stock-menu/choices/mf_assist_and_peaking_value_02'
        plan,chains = execution_plan(list(guides.items()),[split])
        self.assertEqual([name for name,_ in plan],[prepared,split])
        self.assertEqual([name for name,_ in chains[split]],[prepared])
        self.assertEqual(set(guides),expected)

    def test_all_physical_choices_use_the_same_preapply_flag_contract(self):
        actions=stock_choices.catalog('x70-110')
        dials={a['id']:a for a in actions if a['source']=='dial'}
        self.assertEqual(set(dials),{'exposure_compensation','shutter_speed','aperture','focus_mode'})
        for action in dials.values():
            for value in action['values']:
                self.assertEqual(value['key'],value['flag'])
                self.assertIsInstance(value['apply_key'],int)
                self.assertTrue(value['text'])
        self.assertEqual([v['text'] for v in dials['focus_mode']['values']],['S','C','M'])
        self.assertFalse(any(v['text'].endswith(' EV') for v in dials['exposure_compensation']['values']))
        af=next(a for a in actions if a['id']=='af_mode')
        self.assertEqual(af['setting'],dials['focus_mode']['setting'])
        self.assertNotEqual([v['key'] for v in af['values']],
                            [v['key'] for v in dials['focus_mode']['values']])


if __name__=='__main__':
    unittest.main()
