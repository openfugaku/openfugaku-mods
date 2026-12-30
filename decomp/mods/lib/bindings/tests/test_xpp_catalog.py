"""Declared XPP controls are checked against shared physical and scanner contracts."""
import copy
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from decomp.mods.lib.bindings.xpp import actions
from decomp.mods.lib.bindings.xpp.catalog import contract, generate, generate_selected, stock_fn_functions
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
from tools import checked_inputs, firmware_registry as registry, stock_facts


def header_source(directory):
    return (directory / 'bindings_catalog.c').read_text()

# The declaration's file name in the ledger, and as a published fact.
BINDING_ACTIONS = ('binding-actions.json', 'binding-actions.generated.json')


class XppBindingCatalogTests(unittest.TestCase):
    def action_catalog(self):
        return {'schema': 1, 'actions': [], 'legacy_enrollments': [
            {'identifier': 'NEXT_FRAMING_GUIDELINE', 'kind': 'binding', 'owner': 'framing-guideline'},
            {'identifier': 'RAW_VIEW', 'kind': 'action', 'owner': 'raw-view'},
            {'identifier': 'RAW_VIEW', 'kind': 'binding', 'owner': 'raw-view'},
            {'identifier': 'SNAP_FOCUS', 'kind': 'binding', 'owner': 'snap-focus'},
        ]}


    def test_a_button_offers_only_the_keys_stocks_fn_list_lacks(self):
        with tempfile.TemporaryDirectory() as directory:
            generate(Path(directory), StockInputs('xt20-211'), self.action_catalog())
            header = (Path(directory) / 'bindings_catalog.h').read_text()
        # Stock's Fn list has AE-L, AF-L and AE-L/AF-L; it has no Q.
        self.assertIn('#define FUJIMOD_KEY_BINDINGS(X) '
                      'X(AS_QUICK_MENU_BUTTON, QUICK_MENU_BUTTON, "QUICK MENU")\n', header)
        self.assertIn('#define FUJIMOD_KEY_CHOICES(X) X(COMMAND_CONTROL_PRESS, AS_QUICK_MENU_BUTTON) '
                      'X(COMMAND_DIAL_PRESS, AS_QUICK_MENU_BUTTON)\n', header)

    def test_the_stock_fn_list_must_match_its_declaration(self):
        firmware = StockInputs('xt20-211')
        declared = json.loads(stock_facts.registered_ledger_file(firmware.entry, 'binding-actions.json').read_text())[
            'stock_fn_list']
        self.assertEqual(stock_fn_functions(declared, firmware.read),
                         ('ae_lock_button', 'af_lock_button', 'af_ae_lock_button'))
        for change in ({'rows_sha256': '0' * 64}, {'row_count': declared['row_count'] - 1},
                       {'functions': {'quick_menu_button': '0x7a'}}, {'functions': {'menu_button': '0x0f'}}):
            with self.subTest(change), self.assertRaises(ValueError):
                stock_fn_functions({**declared, **change}, firmware.read)

    def test_providerless_legacy_names_do_not_become_xpp_enrollments(self):
        catalog = self.action_catalog()
        catalog['legacy_enrollments'].append(
            {'identifier': 'NEXT_PHOTOMETRY', 'kind': 'action', 'owner': 'identity-only'})
        self.assertEqual(contract(StockInputs('xt20-211'), catalog)[2],
                         ['next_framing_guideline', 'raw_view', 'snap_focus'])

    def test_declared_control_actions_become_providers_where_the_body_allocates_them(self):
        catalog = self.action_catalog()
        catalog['legacy_enrollments'] = [row for row in catalog['legacy_enrollments']
                                         if row['identifier'] != 'RAW_VIEW']
        catalog['actions'] = [
            {'identifier': 'raw_view', 'saved_name': 'raw_view', 'assign': 6, 'owner': 'raw-view'},
            {'identifier': 'f_log', 'saved_name': 'digital_focal_length', 'assign': 4, 'owner': 'other'},
            {'identifier': 'q_only', 'saved_name': 'next_photometry', 'assign': 1, 'owner': 'other'}]
        self.assertEqual(contract(StockInputs('xt20-211'), catalog)[2],
                         ['next_framing_guideline', 'raw_view', 'snap_focus'])

    def test_xe3_payloads_share_checked_controls_and_stock_actions(self):
        target_root = registry.ROOT / 'decomp/mods/targets/xe3-132'
        firmware = registry.load('xe3-132')
        outputs = []
        with tempfile.TemporaryDirectory() as directory:
            for selector in (1, 2):
                target = json.loads((target_root / f'device-{selector}/xe3-132.json').read_text())
                unit = target['unit']
                mapped = checked_inputs.request_unpacked(firmware, unit)
                output = Path(directory) / str(selector)
                inputs = generate_selected(output, target, self.action_catalog())
                self.assertTrue(any(path.endswith('/xe3-132.json') for path in inputs))
                outputs.append([(output / name).read_text() for name in ('bindings_catalog.h', 'bindings_catalog.c')])
        self.assertEqual(outputs[0], outputs[1])
        header, source = outputs[0]
        self.assertIn('#define FUJIMOD_STOCK_PICKER_COUNT 10', header)
        self.assertIn('#define FUJIMOD_CONTROL_DRIVE_DIAL FUJIMOD_CONTROL_COUNT', header)
        self.assertIn('#define FUJIMOD_CONTROL_COUNT 13', header)
        self.assertIn('#define FUJIMOD_BINDING_POSITION_COUNT 20', header)
        self.assertIn('#define FUJIMOD_BINDING_VALUE_CHOICES 28', header)
        self.assertIn('X(QUICK_MENU_BUTTON, 42) X(FN1_BUTTON, 32) '
                      'X(AE_LOCK_BUTTON, 8227) X(AF_LOCK_BUTTON, 8228) '
                      'X(COMMAND_CONTROL_PRESS, 35) X(COMMAND_DIAL_PRESS, 8223) '
                      'X(DRIVE_BUTTON, 16) X(COMMAND_CONTROL, 60) X(COMMAND_CONTROL, 61) '
                      'X(COMMAND_DIAL, 36) X(COMMAND_DIAL, 37)', header)
        self.assertIn('#define FUJIMOD_CONTROL_DRIVE_BUTTON 6', header)
        self.assertIn('#define FUJIMOD_CONTROL_EXPOSURE_COMPENSATION_DIAL 9', header)
        self.assertIn('#define FUJIMOD_CONTROL_SHUTTER_SPEED_DIAL 10', header)
        self.assertIn('#define FUJIMOD_CONTROL_FOCUS_MODE_SELECTOR 11', header)
        self.assertIn('#define FUJIMOD_CONTROL_AUTO_MODE_SELECTOR_LEVER 12', header)
        self.assertIn('{FUJIMOD_CONTROL_TURNING, 0, 0, 0, 0, 60, 61},\n'
                      '    {FUJIMOD_CONTROL_TURNING, 0, 0, 0, 0, 36, 37}', source)
        self.assertIn('keys_exposure_compensation_dial[] = {' +
                      ', '.join(str(key) for key in range(0x302c, 0x3040)) + '};', source)
        self.assertIn('defaults_exposure_compensation_dial[] = {' +
                      ', '.join(str(key) for key in (*range(11, 30), 32)) + '};', source)
        self.assertIn('keys_shutter_speed_dial[] = {' +
                      ', '.join(str(key) for key in range(0x302b, 0x301a, -1)) + '};', source)
        self.assertIn('"125", "180X", "250"', source)
        self.assertIn('defaults_shutter_speed_dial[] = '
                      '{15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 24, 25, 26, 27, 28, 29, 32};', source)
        self.assertIn('keys_focus_mode_selector[] = {23, 24, 25};', source)
        self.assertIn('defaults_focus_mode_selector[] = {32, 29, 28};', source)
        self.assertIn('keys_auto_mode_selector_lever[] = {8225, 8224};', source)
        self.assertIn('defaults_auto_mode_selector_lever[] = {11, 32};', source)
        self.assertIn('X(NEXT_FRAMING_GUIDELINE)', header)
        self.assertNotIn('{"drive", FUJIMOD_BINDING_DRIVE}', header)
        self.assertIn('FUJIMOD_BINDING_ISO, 620, 28, 1, 0', source)
        for key, caption in ((0, 0x83c), (32, 0x746), (33, 0x794), (34, 0x796)):
            self.assertIn(f'{{{key}, "{key}", 0, {caption}}},', source)
        self.assertIn('FUJIMOD_BINDING_NR, 487, 9, 0, 0', source)

    def test_xe3_catalog_rejects_mismatched_device_selector(self):
        path = registry.ROOT / 'decomp/mods/targets/xe3-132/device-1/xe3-132.json'
        target = dict(json.loads(path.read_text()), device_selector=2)
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaisesRegex(ValueError, 'target unit does not match device selector 2'):
                generate_selected(Path(directory), target, self.action_catalog())

    def test_body_controls_have_checked_scanner_and_encoder_inputs(self):
        firmware = StockInputs('xt20-211')
        controls,key_rows,triggers,actions_catalog,drive_values,_=contract(firmware, self.action_catalog())
        self.assertEqual([(action['id'], action['label']) for action in actions_catalog], [
            ('iso', 'ISO'),
            ('photometrymode', 'PHOTOMETRY'),
            ('film_simulation', 'FILM SIMULATION'),
            ('white_balance', 'WHITE BALANCE'),
            ('drange', 'D RANGE'),
            ('highlight', 'HIGHLIGHT TONE'),
            ('shadow', 'SHADOW TONE'),
            ('stillcolor', 'COLOR'),
            ('sharpness', 'SHARPNESS'),
            ('nr', 'NOISE REDUCTION'),
            ('pixel', 'IMAGE SIZE'),
            ('quality', 'IMAGE QUALITY'),
            ('selftimer', 'SELF-TIMER'),
            ('shutter_type', 'SHUTTER TYPE'),
        ])
        action = actions_catalog[0]
        setting,values,defaults=action['setting'],action['values'],action['position_defaults']
        self.assertEqual(controls[:3],[
            dict(id='quick_menu_button',physical_id='quick_menu_button',label='Q BUTTON',kind='button',key=42,press_only=False),
            dict(id='ae_lock_button',physical_id='ae_lock_button',label='AE-L',kind='button',key=8227,press_only=False),
            dict(id='af_lock_button',physical_id='af_lock_button',label='AF-L',kind='button',key=8228,press_only=False),
        ])
        # The third steps follow the first eight, whose saved indices stay as they were.
        ev_keys = [12351,12332,12335,12338,12341,12344,12347,12350,
                   12333,12334,12336,12337,12339,12340,12342,12343,12345,12346,12348,12349]
        self.assertEqual(controls[3]['keys'], ev_keys)
        self.assertEqual(controls[3]['positions'],
            ['C','+3','+2','+1','0','-1','-2','-3','+2 2/3','+2 1/3','+1 2/3','+1 1/3','+2/3','+1/3',
             '-1/3','-2/3','-1 1/3','-1 2/3','-2 1/3','-2 2/3'])
        self.assertEqual(controls[4:8],[
            dict(id='command_control',physical_id='front_command_dial',label='FRONT COMMAND DIAL',
                 kind='turning',decrease=60,increase=61),
            dict(id='command_control_press',physical_id='front_command_dial',
                 label='FRONT COMMAND DIAL PRESS',kind='button',key=8223,press_only=False),
            dict(id='command_dial',physical_id='rear_command_dial',label='REAR COMMAND DIAL',
                 kind='turning',decrease=36,increase=37),
            dict(id='command_dial_press',physical_id='rear_command_dial',
                 label='REAR COMMAND DIAL PRESS',kind='button',key=35,press_only=False),
        ])
        # Position controls retain their existing binding indices.
        self.assertEqual(controls[8],dict(id='drive_dial',physical_id='drive_dial',label='DRIVE DIAL',
            kind='position',keys=[20534,20532,20533,20531,20530,20529,20527,8226,20528,20526],
            positions=['movie','BKT1','BKT2','CH','CL','S','Adv.1','Adv.2','multiple_exposure','panorama']))
        # The newly checked 180X is appended to preserve all saved position indices.
        self.assertEqual(controls[9],dict(id='shutter_speed_dial',physical_id='shutter_speed_dial',
            label='SHUTTER DIAL',kind='position',
            keys=[12315,12316,12317,12318,12319,12320,12322,12323,12324,12325,12326,12327,12328,
                  12329,12330,12331,12321],
            positions=['A','4000','2000','1000','500','250','125','60','30','15','8','4','2','1','T','B','180X']))
        self.assertEqual(controls[10],dict(id='auto_mode_selector_lever',
            physical_id='auto_mode_selector_lever',label='AUTO LEVER',kind='position',
            keys=[8225,8224],positions=['manual','AUTO']))
        # The focus-mode selector is a three-position switch read by scanner rows
        # 71/72/73 (events 23/24/25); its reader calls key_is_set on those codes.
        self.assertEqual(controls[11],dict(id='focus_mode_selector',
            physical_id='focus_mode_selector',label='FOCUS MODE',kind='position',
            keys=[23,24,25],positions=['S','C','M']))
        self.assertEqual(key_rows[3:23],[("exposure_compensation_dial",key) for key in ev_keys])
        self.assertEqual([row for row in key_rows if row[0] == "drive_dial"],[("drive_dial",key)
            for key in (20534,20532,20533,20531,20530,20529,20527,8226,20528,20526)])
        self.assertEqual([row for row in key_rows if row[0] == "shutter_speed_dial"],[("shutter_speed_dial",key)
            for key in (12315,12316,12317,12318,12319,12320,12322,12323,12324,12325,12326,12327,
                        12328,12329,12330,12331,12321)])
        self.assertEqual([row for row in key_rows if row[0] in
                          ("auto_mode_selector_lever", "focus_mode_selector")],[("auto_mode_selector_lever",8225),
                        ("auto_mode_selector_lever",8224),("focus_mode_selector",23),
                        ("focus_mode_selector",24),("focus_mode_selector",25)])
        self.assertEqual(triggers,[
            'next_framing_guideline','raw_view','snap_focus',
        ])
        self.assertEqual(setting,544)
        self.assertEqual(action['binding'],'FUJIMOD_BINDING_ISO')
        self.assertEqual(action['label'],'ISO')
        self.assertEqual(action['directional'],1)
        self.assertEqual(action['defaults'],[32,29,26,23,20,17,14,11,28,27,25,24,22,21,19,18,16,15,13,12])
        self.assertEqual([item['key'] for item in values],
            [31,30,29,28,27,26,25,24,23,22,21,20,19,18,17,16,15,14,13,12,11,8,0,32,33,34])
        self.assertEqual(defaults,{
            'exposure_compensation_dial':[32,29,26,23,20,17,14,11,28,27,25,24,22,21,19,18,16,15,13,12],
            'shutter_speed_dial':[32,29,28,27,26,25,24,23,22,21,20,19,18,17,16,15,24],
            'auto_mode_selector_lever':[11,32],
            'focus_mode_selector':[32,29,28]})
        self.assertEqual(drive_values,[
            dict(key=20534,name='movie',caption='MOVIE',target=True),
            dict(key=20532,name='BKT1',caption='BKT1',target=True),
            dict(key=20533,name='BKT2',caption='BKT2',target=True),
            dict(key=20531,name='ch',caption='CH',target=True),
            dict(key=20530,name='cl',caption='CL',target=True),
            dict(key=20529,name='s',caption='S',target=True),
            dict(key=20527,name='adv1',caption='ADV. 1',target=False),
            dict(key=8226,name='adv2',caption='ADV. 2',target=False),
            dict(key=20528,name='multiple_exposure',caption='MULTI',target=True),
            dict(key=20526,name='panorama',caption='PANO',target=True),
        ])

    def test_scanner_positions_must_be_unclaimed_and_unbroken(self):
        for change, message in (
                (lambda rows: rows[0].update(row='row-42'), 'not one unclaimed scanner row'),
                (lambda rows: rows[0].update(id='+3'), 'repeats a checked position'),
                (lambda rows: rows.pop(), 'leave a gap')):
            firmware = StockInputs('xt20-211')
            original = firmware.json

            def read(path):
                document = original(path)
                if path.name not in BINDING_ACTIONS:
                    return document
                document = copy.deepcopy(document)
                change(next(row for row in document['controls']
                            if row['id'] == 'exposure_compensation_dial')['scanner_positions'])
                return document
            with self.subTest(message), patch.object(firmware, 'json', side_effect=read):
                with self.assertRaisesRegex(ValueError, message):
                    contract(firmware, self.action_catalog())

    def test_function_buttons_are_appended_with_scanner_proofs(self):
        controls,*_=contract(StockInputs('xt20-211'), self.action_catalog())
        self.assertEqual([(row['id'],row['key']) for row in controls[12:]],[
            ('fn1_button',32),('selector_up_button',2),('selector_right_button',5),
            ('selector_down_button',3),('selector_left_button',4),('delete_button',8252),
        ])
        with tempfile.TemporaryDirectory() as d:
            inputs=generate(Path(d), StockInputs('xt20-211'), self.action_catalog())
            header=(Path(d)/'bindings_catalog.h').read_text()
            self.assertIn('FUJIMOD_CONTROL_COUNT 18',header)
            self.assertIn('FUJIMOD_BINDING_POSITION_COUNT 20',header)
            self.assertIn('extern const unsigned int *const fujimod_control_defaults',header)
            self.assertIn('#define FUJIMOD_STOCK_PICKER_COUNT 14',header)
            self.assertIn('FUJIMOD_STOCK_ACTION_COUNT 15',header)
            self.assertIn(
                '#define FUJIMOD_CURATED_STOCK_ACTIONS(X) X(ISO) X(PHOTOMETRYMODE) X(FILM_SIMULATION) X(WHITE_BALANCE) X(DRANGE) '
                'X(HIGHLIGHT) X(SHADOW) X(STILLCOLOR) X(SHARPNESS) X(NR) X(PIXEL) X(QUALITY) '
                'X(SELFTIMER) X(SHUTTER_TYPE) X(DRIVE)', header)
            self.assertIn('FUJIMOD_BINDING_VALUE_CHOICES 26',header)
            self.assertIn('FUJIMOD_BINDING_DRIVE_MODE_CAPACITY 4',header)
            self.assertIn('FUJIMOD_BINDING_STOCK_REFRESH 0x110u',header)
            self.assertIn('X(20534, "movie", "MOVIE", 1)',header)
            self.assertIn('X(20532, "BKT1", "BKT1", 1)',header)
            self.assertIn('X(20527, "adv1", "ADV. 1", 0)',header)
            self.assertIn('X(8226, "adv2", "ADV. 2", 0)',header)
            self.assertIn('X(20526, "panorama", "PANO", 1)',header)
            self.assertIn('{"drive", FUJIMOD_BINDING_DRIVE}',header)
            choices = ['stock','iso','photometrymode','film_simulation','white_balance','drange','highlight','shadow','stillcolor',
                       'sharpness','nr','pixel','quality','selftimer','shutter_type','drive']
            choice_offsets = [header.index('{"' + name + '",') for name in choices]
            self.assertEqual(choice_offsets, sorted(choice_offsets))
            self.assertIn('X(QUICK_MENU_BUTTON, 42)',header)
            self.assertIn('X(AE_LOCK_BUTTON, 8227)',header)
            self.assertIn('X(AF_LOCK_BUTTON, 8228)',header)
            self.assertIn('X(ae_lock_button, AE_LOCK_BUTTON, 2, "AE-L", BUTTON)',header)
            self.assertIn('X(command_dial, COMMAND_DIAL, 7, "REAR COMMAND DIAL", TURNING)',header)
            self.assertIn('X(drive_dial, DRIVE_DIAL, 9, "DRIVE DIAL", POSITION)',header)
            self.assertIn('X(shutter_speed_dial, SHUTTER_SPEED_DIAL, 10, "SHUTTER DIAL", POSITION)',header)
            self.assertIn('X(auto_mode_selector_lever, AUTO_MODE_SELECTOR_LEVER, 11, "AUTO LEVER", POSITION)',header)
            self.assertIn('X(focus_mode_selector, FOCUS_MODE_SELECTOR, 12, "FOCUS MODE", POSITION)',header)
            self.assertIn('X(FOCUS_MODE_SELECTOR, 23)',header)
            source=(Path(d)/'bindings_catalog.c').read_text()
            self.assertIn('{FUJIMOD_BINDING_ISO, 544, 26, 1, 1, "ISO", stock_values_iso},',source)
            self.assertIn('{FUJIMOD_BINDING_QUALITY, 458, 5, 0, 0, "IMAGE QUALITY", stock_values_quality},',source)
            self.assertIn('names_drive_dial[] = {"movie", "BKT1", "BKT2", "CH", "CL", "S", '
                          '"Adv.1", "Adv.2", "multiple_exposure", "panorama"};', source)
            self.assertIn('display_drive_dial[] = {"MOVIE", "BKT1", "BKT2", "CH", "CL", "S", '
                          '"ADV. 1", "ADV. 2", "MULTI", "PANO"};', source)
            self.assertIn('{FUJIMOD_CONTROL_POSITION, 10, 0, keys_drive_dial, names_drive_dial, 0, 0}', source)
            display_table = next(line for line in source.splitlines()
                                 if line.startswith('const char *const *const fujimod_control_positions['))
            self.assertEqual(display_table.split('{', 1)[1].split(', ')[8], 'display_drive_dial')
            # Native stock caption resources are kept distinct from literal numeric labels.
            self.assertIn('{0, "0", 0, 1220},',source)
            self.assertIn('{0, "0", "L", 0},',source)
            self.assertIn('defaults_shutter_speed_dial[] = {32, 29, 28, 27, 26, 25, 24, 23, 22, 21, 20, 19, 18, 17, 16, 15, 24}',source)
            self.assertIn('defaults_auto_mode_selector_lever[] = {11, 32}',source)
            self.assertIn('defaults_focus_mode_selector[] = {32, 29, 28}',source)
            self.assertIn('X(FN1_BUTTON, 32)',header)
            self.assertIn('X(SELECTOR_UP_BUTTON, 2)',header)
            self.assertIn('X(COMMAND_CONTROL_PRESS, 8223)',header)
            self.assertIn('X(COMMAND_DIAL_PRESS, 35)',header)
            self.assertIn('X(fn1_button, FN1_BUTTON, 13, "Fn1", BUTTON)',header)
            menu_macro=next(line for line in header.splitlines()
                            if line.startswith('#define FUJIMOD_BINDING_MENU_ROWS(X)'))
            self.assertNotRegex(menu_macro,r'\);(?:\s|$)')
            dial_macro = next(line for line in header.splitlines()
                              if line.startswith('#define FUJIMOD_BINDING_DIAL_MENU_ROWS(X)'))
            self.assertIn('X(command_dial_press, COMMAND_DIAL_PRESS,', dial_macro)
            self.assertNotIn('X(fn1_button, FN1_BUTTON,', dial_macro)
            self.assertNotIn('X(quick_menu_button, QUICK_MENU_BUTTON,', dial_macro)
            self.assertIn('FUJIMOD_XPP_PROVIDER_ACTIONS(X) X(NEXT_FRAMING_GUIDELINE) X(RAW_VIEW) X(SNAP_FOCUS)',header)
            self.assertNotIn('NEXT_PHOTOMETRY', header)
            self.assertIn('fujimod_control_catalog_count = 18', source)
            self.assertTrue(any(p.endswith(BINDING_ACTIONS) for p in inputs))
            self.assertTrue(any(p.endswith(('control-links.json', 'control-links.generated.json')) for p in inputs))

    def test_only_delete_is_declared_press_only(self):
        firmware = StockInputs('xt20-211')
        controls, *_ = contract(firmware, self.action_catalog())
        self.assertEqual([row['id'] for row in controls if row.get('press_only')], ['delete_button'])
        with tempfile.TemporaryDirectory() as d:
            generate(Path(d), firmware, self.action_catalog())
            source = (Path(d) / 'bindings_catalog.c').read_text()
        self.assertIn('{FUJIMOD_CONTROL_BUTTON, 0, 1, 0, 0, 0, 8252},', source)
        self.assertIn('{FUJIMOD_CONTROL_BUTTON, 0, 0, 0, 0, 0, 32},', source)

        original = firmware.json

        def read(path):
            document = original(path)
            if path.name == 'binding-actions.json':
                next(row for row in document['controls']
                     if row['id'] == 'delete_button')['input']['release'] = 'no'
            return document

        with patch.object(firmware, 'json', side_effect=read):
            with self.assertRaisesRegex(ValueError, 'release must be true or false: delete_button'):
                contract(firmware, self.action_catalog())

    def test_generated_stock_actions_match_the_checked_declaration(self):
        firmware = StockInputs('xt20-211')
        declared = firmware.json(actions.default_path(firmware))
        document = actions.build(firmware, declared)
        self.assertEqual(document, declared)
        self.assertEqual([action['id'] for action in document['stock_actions']],
            ['iso','photometrymode','film_simulation','white_balance','drange','highlight','shadow','stillcolor',
             'sharpness','nr','pixel','quality','selftimer','shutter_type'])

    def test_selected_buttons_do_not_require_position_controls(self):
        firmware = StockInputs('xt20-211')
        original = firmware.json

        def read(path):
            document = original(path)
            if path.name not in BINDING_ACTIONS:
                return document
            document['controls'] = [row for row in document['controls'] if row['kind'] == 'button']
            document['controls'][0]['label'] = 'Q'
            del document['evidence']['drive_dial']
            iso = document['stock_actions'][0]
            del iso['ev_default_keys'], iso['position_defaults']
            return document

        with patch.object(firmware, 'json', side_effect=read), tempfile.TemporaryDirectory() as directory:
            output = Path(directory)
            controls, _, _, stock, drive, _ = contract(firmware, self.action_catalog())
            self.assertEqual(controls[0]['label'], 'Q')
            self.assertEqual(stock[0]['position_defaults'], {})
            self.assertEqual(drive, [])
            generate(output, firmware, self.action_catalog())
            header = (output / 'bindings_catalog.h').read_text()
            self.assertIn('#define FUJIMOD_BINDING_POSITION_COUNT 0', header)
            self.assertIn('#define FUJIMOD_CONTROL_DRIVE_DIAL FUJIMOD_CONTROL_COUNT', header)
            self.assertNotIn('{"drive", FUJIMOD_BINDING_DRIVE}', header)

    def test_stock_action_needs_a_checked_caption_source(self):
        firmware = StockInputs('xt20-211')
        original = firmware.json
        def read(path):
            document = original(path)
            if path.name not in BINDING_ACTIONS:
                return document
            document = copy.deepcopy(document)
            document['stock_actions'][0]['setting'] = 444
            document['stock_actions'][0]['setting_name'] = 'UI_SETP_LEQ'
            return document
        with patch.object(firmware, 'json', side_effect=read):
            with self.assertRaisesRegex(ValueError, 'no checked caption source'):
                contract(firmware, self.action_catalog())

    def test_changed_stock_picker_rows_or_code_table_refuse(self):
        for change in ('code_sha256','row_keys','menu_node_sha256'):
            firmware = StockInputs('xt20-211')
            original = firmware.json
            def read(path):
                document = original(path)
                if path.name not in BINDING_ACTIONS:
                    return document
                document = copy.deepcopy(document)
                if change == 'row_keys':
                    document['stock_actions'][0]['row_keys'][0] = 30
                else:
                    document['stock_actions'][0][change] = '0' * 64
                return document
            with self.subTest(change=change), patch.object(firmware, 'json', side_effect=read):
                with self.assertRaises(ValueError):
                    contract(firmware, self.action_catalog())

    def test_changed_scanner_bytes_refuse(self):
        firmware=StockInputs('xt20-211')
        with patch.object(firmware,'read',side_effect=lambda address,size: bytes(size)):
            with self.assertRaisesRegex(ValueError,'scanner bytes differ'):contract(firmware, self.action_catalog())

    def test_changed_drive_dial_contract_refuses(self):
        for address, message in (
                (0xde6040, 'Stock drive keys differ'),
                (0x1571260, 'scanner event argument changed'),
                (0xc12e74, 'refresh event argument changed')):
            firmware = StockInputs('xt20-211')
            original = firmware.read
            def read(location, size):
                return bytes(size) if location == address else original(location, size)
            with self.subTest(address=hex(address)), patch.object(firmware, 'read', side_effect=read):
                with self.assertRaisesRegex(ValueError, message):
                    contract(firmware, self.action_catalog())

    def test_changed_input_evidence_refuses(self):
        firmware=StockInputs('xt20-211')
        original=firmware.json
        def read(path):
            document=original(path)
            if path.name not in BINDING_ACTIONS:return document
            document=copy.deepcopy(document)
            fn1 = next(row for row in document['controls'] if row['id'] == 'fn1_button')
            fn1['input']['physical_key'] += 1
            return document
        with patch.object(firmware,'json',side_effect=read):
            with self.assertRaisesRegex(ValueError,'input evidence differs'):
                contract(firmware, self.action_catalog())

    def test_undeclared_controls_and_ordinary_picker_identities_refuse(self):
        for change in ('control','kind','trigger'):
            firmware=StockInputs('xt20-211')
            original=firmware.json
            def read(path):
                document=original(path)
                if path.name not in BINDING_ACTIONS:return document
                document=copy.deepcopy(document)
                if change=='control':document['controls'][1]['id']='front_command_dial'
                elif change=='kind':document['controls'][1]['kind']='position'
                else:document['triggers']=['photometrymode']
                return document
            with self.subTest(change=change), patch.object(firmware,'json',side_effect=read):
                with self.assertRaises(ValueError):contract(firmware, self.action_catalog())
