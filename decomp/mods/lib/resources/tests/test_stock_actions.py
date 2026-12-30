"""Stock Q/Fn adapters, with explicit stock setting boundaries in DriverHarness.

The stock current/availability/apply calls are substituted to isolate receiver
transactions. These are not full-board walkthrough or physical camera evidence.
Every compiled value is checked; availability never removes a requirement.
"""
from hashlib import sha256
import importlib.util
import json
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile

LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.resources.stock_assignment_catalog import added_surfaces
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
spec = importlib.util.spec_from_file_location('stock_qfn_catalog', LIB/'qfn-stock/generate.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)
STOCK_ACTIONS = generator.stock_choices.curated('x70-110')
STOCK_INPUTS = generator.stock_choices.inputs('x70-110')

# x70_stock_actions.h reserves five slots when lib-drive-modes or lib-drive-action is linked.
DRIVE_EXTENSION_CAPACITY = 5
Q_MENU, FN_MENU = 0xad, 0xa6


def test_drive_bridge_requires_drive_action(tmp_path):
    assets = json.loads((LIB / 'qfn-stock/assets.json').read_text())
    assert 'lib-drive-action' in assets['generate'][0]['selection']
    for selection, expected in [(('lib-drive-modes',), 0), (('lib-drive-action',), 1)]:
        generator.generate(tmp_path, 'x70-110', selection)
        header = (tmp_path / 'qfn_stock_selection.generated.h').read_text()
        assert f'#define FM_QFN_STOCK_DRIVE_ACTION {expected}' in header


class StockActionsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.actions = STOCK_ACTIONS
        cls.build = modtest.runtime(LIB / 'tests/stock-actions-fixture')
        cls.manifest = modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as stream:
            elf = ELFFile(stream)
            symbols = elf.get_section_by_name('.symtab')
            cls.qfn_layout = struct.unpack('<19I',elf.get_section_by_name('.x70mod.qfn_walkthrough_layout').data())
            assert cls.qfn_layout[:2] == (0x78575451,6)
            cls.symbols = {s.name: s['st_value'] for s in symbols.iter_symbols()}
            cls.action_stride = symbols.get_symbol_by_name('qfn_stock_actions')[0]['st_size']//len(cls.actions)
            for name in ('function_count', 'choice_count'):
                counter, = (s for s in symbols.get_symbol_by_name(name) if s['st_info']['type'] == 'STT_OBJECT')
                cls.symbols[name] = counter['st_value']
            source = None
            cls.pixel_provider_init = None
            for symbol in symbols.iter_symbols():
                if symbol['st_info']['type'] == 'STT_FILE':
                    source = symbol.name
                elif source == 'stock_pixel.c' and symbol.name == 'init':
                    cls.pixel_provider_init = symbol['st_value']

    def setUp(self):
        self.f = NativeFixture(self.build, max_instructions=20_000_000, native_setup=self.isolate_pixel_provider)
        self.foreign_bindings = self.registered_bindings()
        init, = (entry for entry in self.manifest['inits']
                 if entry['mod'] == 'lib-resources/qfn-stock-menu'
                 and entry['name'] == 'qfn_stock_init' and entry['stage'] == 'overlays')
        self.f._initialize(init)
        self.assertEqual(self.word('qfn_stock_status'), 0)
        self.assertEqual(self.word('x70_menu_status'), 0)
        bindings = self.registered_bindings()
        foreign_count = len(self.foreign_bindings)
        self.assertEqual(bindings[:foreign_count], self.foreign_bindings)
        stock_bindings = bindings[foreign_count:]
        owners = [self.symbols['qfn_stock_'+action['id']] for action in self.actions]
        self.assertEqual(len(set(owners)), 29)
        owner_offset = self.qfn_layout[3]
        self.assertEqual([self.word(binding+owner_offset) for binding in stock_bindings], owners)
        self.assertTrue(set(owners).isdisjoint(self.word(binding+owner_offset)
                                               for binding in self.foreign_bindings))
        self.stock_bindings = dict(zip(owners, stock_bindings))
        self.protected = [sha256(self.f.h.read(p, 0x170c)).hexdigest() for p in (0xbe0a00,0xc9bef0,0xc9d5fc,0xd08358)]

    def isolate_pixel_provider(self, fixture):
        if self.pixel_provider_init is not None:
            init, = (entry for entry in self.manifest['inits'] if entry['mod'] == 'aspect-ratio'
                     and entry['stage'] == 'late' and int(entry['address'], 16) == self.pixel_provider_init)
            fixture.h.stub(int(init['address'], 16), 0,
                           label='Isolate stock PIXEL and explicit provider registration from aspect-ratio')

    def call(self, name, *args):
        return self.f.call(self.symbols[name], args)

    def word(self, name):
        return self.f.get(self.symbols[name] if isinstance(name, str) else name)

    def registered_bindings(self):
        used = self.word(self.qfn_layout[10])
        self.assertLessEqual(used, self.qfn_layout[16])
        return [self.word(self.qfn_layout[11]+4*index) for index in range(used)]

    def test_qfn_name_lookup_reads_one_choice_snapshot(self):
        self.assertEqual(self.call('stock_action_lookup_contract'),0)

    def test_choice_count_does_not_rebuild_picker_artwork(self):
        action=next(action for action in self.actions if action['id']=='sharpness')
        owner=self.symbols['qfn_stock_sharpness']
        binding=self.stock_bindings[owner]
        tiles=[]
        self.f.h.stub(self.symbols['qfn_stock_menu_tile'],
                      lambda call:tiles.append(call.arg(1)) or 0,
                      label='Count artwork work without replacing choice queries')
        self.assertEqual(self.call('action_count',binding),len(action['values']))
        self.assertEqual(tiles,[])
        # Picker entry still prepares all of its current artwork.
        self.f.h.stub(self.symbols['ui_setting_current_value'],0,
                      label='Explicit current stock sharpness value')
        self.call('action_current',binding)
        self.assertEqual(tiles,list(range(len(action['values']))))

    def test_drive_capacity_matches_native_values_and_linked_extension(self):
        from tools.walkthroughs.inventory import Inventory
        inventory=Inventory(self.build)
        item=inventory.items[inventory.symbols['qfn_stock_drive']]
        drive=next(action for action in self.actions if action['id']=='drive')
        has_extension = any(library['name'] == 'drive-modes' for library in self.manifest['libs'])
        extra_capacity = DRIVE_EXTENSION_CAPACITY if has_extension else 0
        self.assertEqual(item['choice_capacity'], len(drive['values']) + extra_capacity)

    def test_feature_provider_preserves_action_keys_and_rejects_duplicate_ownership(self):
        action = next(row for row in self.actions if row['id'] == 'pixel')
        pointer = self.symbols['qfn_stock_actions'] + self.actions.index(action)*self.action_stride
        calls = []
        self.f.h.stub(self.symbols['ui_setting_current_value'], 7,
                      label='Declared feature-owned current-value callback')
        self.f.h.stub(self.symbols['ui_apply_setting'],
                      lambda call: calls.append(call.arg(0)) or 0,
                      label='Declared feature-owned apply callback')
        provider = self.f.h.alloc(12, data=struct.pack('<3I', action['setting'],
            self.symbols['ui_setting_current_value'], self.symbols['ui_apply_setting']))
        self.assertEqual(self.call('x70_stock_action_register', 0), 0xffffffff)
        self.assertEqual(self.call('x70_stock_action_register', provider), 0)
        self.assertEqual(self.call('x70_stock_action_register', provider), 0xffffffff)
        self.assertEqual(self.call('qfn_stock_current', pointer), 7)
        for value in action['values']:
            self.call('qfn_stock_apply', pointer, value['key'])
        self.assertEqual(calls, [value['key'] for value in action['values']])
        self.call('qfn_stock_apply', pointer, 0xffff)
        self.assertEqual(len(calls), len(action['values']))

    def test_curated_actions_add_only_missing_assignments_and_keep_complete_artwork(self):
        owners = {'resource-stock-actions-fixture', 'lib-resources/qfn-stock-menu'}
        owned_symbols = {symbol['name'] for symbol in self.manifest['symbols'] if symbol['mod'] in owners}
        rows = [row for row in self.manifest['menu_rows']['items'] if row['name'] in owned_symbols]
        self.assertEqual(sum(row['bytes'] for row in rows), 0)
        self.assertFalse(any(row['page'] or row['event'] for row in rows))
        buffer = self.f.h.alloc(8)
        choices_offset = self.qfn_layout[4]
        assignment_offset = self.qfn_layout[17]
        fn_index = sum(bool(self.word(binding+assignment_offset) & 2)
                       for binding in self.foreign_bindings)
        q_index = sum(bool(self.word(binding+assignment_offset) & 1 and self.word(binding+choices_offset))
                      for binding in self.foreign_bindings)
        for action in self.actions:
            surfaces = added_surfaces(generator.stock_choices.inputs('x70-110'),action)
            fn_key = 47+fn_index if 'fn' in surfaces else 0x7ffffffe
            q_key = 31+q_index if 'q' in surfaces else 0x7ffffffe
            fn_index += 'fn' in surfaces
            q_index += 'q' in surfaces
            with self.subTest(action=action['id']):
                owner = self.symbols['qfn_stock_'+action['id']]
                setting = self.call('x70_mod_setting_id_for_owner', owner)
                self.assertGreaterEqual(setting, 0x7000)
                self.assertEqual(self.call('x70_qfn_assign', 5, owner), 0 if 'fn' in surfaces else 0xffffffff)
                self.assertEqual(self.call('x70_qfn_q_assign', 7, owner), 0 if 'q' in surfaces else 0xffffffff)
                self.assertEqual(self.call('x70_qfn_fn_key', 47, owner), fn_key)
                self.assertEqual(self.call('x70_qfn_q_key', 31, owner), q_key)
                binding = self.stock_bindings[owner]
                self.assertEqual(self.word(binding+assignment_offset),int('q' in surfaces) | int('fn' in surfaces)<<1)
                if 'fn' in surfaces:
                    self.assertEqual(self.call('x70_qfn_fn_assignment_read', 0x197, 0), setting)
                    view = self.symbols['x70_qfn_fn_view']
                    self.assertEqual(self.word(view+8), setting)
                    children = self.word(view+24)
                    choice_count = len(action['values'])
                    if action['id'] == 'drive' and 'x70_drive_mode_count' in self.symbols and self.word('x70_drive_mode_count'):
                        # DRIVE adds each mode's count (word 5) except a plain mode's (6) and one's with its own action (14).
                        for row in range(self.word('x70_drive_mode_count')):
                            mode = self.word(self.symbols['x70_drive_modes']+4*row)
                            if not self.word(mode+6*4) and not self.word(mode+14*4):
                                choice_count += self.word(mode+5*4)
                    keys = [self.word(children+8*i) for i in range(choice_count+2)]
                    self.assertEqual(keys, [0x7ffffffd, *range(choice_count), 0x7ffffffe])
                for value, data in enumerate(action['values']):
                    self.call('qfn_stock_menu_tile', owner, value, buffer)
                    primary, secondary = struct.unpack('<2I', self.f.h.read(buffer, 8))
                    self.assertNotEqual(primary, 0)
                    if data['flag']:
                        self.assertEqual(self.word(primary),0x58545852)
                        self.assertEqual(self.word(primary+24),96)
                        text=self.word(primary+4)
                        self.assertEqual(self.f.h.read(text,64).split(b'\0',1)[0].decode(),data['text'])
                    if 0xde6 < data['caption'] < (1<<25):
                        self.assertEqual(self.call('qfn_stock_menu_resource',owner,value),0)
                        self.assertNotEqual(primary,data['caption'])
                    if data['primary']:
                        expected = data['primary']
                        if action['id'] == 'iso' and data['key'] == 0:
                            expected = 0xff0005a8  # The stock ISO AUTO sprite replaces the placeholder.
                            self.assertEqual(self.call('qfn_stock_menu_column', owner, value), expected)
                        self.assertEqual((primary, secondary), (expected, data['secondary']))
        self.assertEqual(self.word('function_count'),fn_index)
        self.assertEqual(self.word('choice_count'),q_index)
        self.assertEqual(self.protected, [sha256(self.f.h.read(p,0x170c)).hexdigest() for p in (0xbe0a00,0xc9bef0,0xc9d5fc,0xd08358)])

    def test_native_renderer_projection_preserves_each_stock_choice_key(self):
        output = self.f.h.alloc(8)
        layout = self.qfn_layout
        for action in self.actions:
            owner = self.symbols['qfn_stock_'+action['id']]
            binding = self.stock_bindings[owner]
            callback = self.word(binding+layout[18])
            self.assertEqual(bool(callback),action['source']=='menu',action['id'])
            if not callback:
                continue
            context = self.word(self.word(binding+layout[6])+layout[8])
            for index,value in enumerate(action['values']):
                self.assertEqual(self.f.call(callback,(context,index,output)),1)
                self.assertEqual(struct.unpack('<2I',self.f.h.read(output,8)),
                                 (action['setting'],value['key']))
            for index in (len(action['values']),0x7ffffffd,0x7ffffffe):
                self.f.h.write(output,b'nochange')
                self.assertEqual(self.f.call(callback,(context,index,output)),0)
                self.assertEqual(self.f.h.read(output,8),b'nochange')
        self.assertEqual(self.protected,[sha256(self.f.h.read(p,0x170c)).hexdigest()
                         for p in (0xbe0a00,0xc9bef0,0xc9d5fc,0xd08358)])

    def assert_receiver_applies_each_value(self, menu, action_id):
        applied = []
        self.f.h.stub(self.symbols['ui_setting_availability'], lambda call: 0,
                      label='Explicit stock availability boundary: allow every declared choice')
        self.f.h.stub(self.symbols['ui_apply_setting'], lambda call: applied.append((call.arg(0),call.arg(1))) or 0,
                      label='Explicit native Apply boundary; hardware effects are outside this routine test')
        self.f.h.stub(self.symbols['ui_input_swap_state'], lambda call: 0,
                      label='Explicit stock input-state swap boundary')
        self.f.h.stub(self.symbols['ui_setting_set_current_profile_value_forward'],
            lambda call: applied.append(('drive',call.arg(0),call.arg(1))) or 0,
            label='Explicit Drive profile boundary; native mode preparation remains separately declared')
        # Mode changes have explicit state-preparation boundaries.
        for name in (
                     'ui_select_record_action_with_setting_override','ui_record_mode_from_command',
                     'ui_prepare_record_mode_settings'):
            self.f.h.stub(self.symbols[name], lambda call: 0, label='Explicit stock action preparation: '+name)
        self.entry = 0
        self.entry_mode = 0
        modes = {v["mode_setting"] for a in self.actions for v in a["values"] if v.get("mode_setting")}
        for name in ('ui_setting_current_value', 'ui_setting_get_current_profile_value_forward',
                     'ui_read_available_iso_profile_code'):
            self.f.h.stub(self.symbols[name], lambda call: self.entry_mode if call.arg(0) in modes else self.entry,
                          label='Explicit stock current boundary: different entry value')
        matched_action = False
        for action in self.actions:
            if action['id'] != action_id:
                continue
            matched_action = True
            surfaces = added_surfaces(STOCK_INPUTS,action)
            if menu == Q_MENU and 'q' not in surfaces:
                self.fail(f"{action_id} has no Q assignment surface")
            owner = self.symbols['qfn_stock_'+action['id']]
            setting = self.call('x70_mod_setting_id_for_owner', owner)
            if 'q' in surfaces:
                self.assertEqual(self.call('x70_qfn_q_assign', 7, owner), 0)
            for index, value in enumerate(action['values']):
                with self.subTest(action=action['id'], menu=menu, value=index):
                    entry_value = action['values'][(index+1)%len(action['values'])]
                    entry = entry_value['key']
                    self.entry_mode = entry_value.get('mode_key',0)
                    self.entry = (self.call('uicom_map_setting_code',action['setting'],entry_value['apply_key'],0,1)
                                  if action['source']=='drive' else entry)
                    for accept in (0,1):
                        if action['source']=='dial':
                            for choice in action['values']:
                                self.call('ui_setting_mode_flag_clear',choice['flag'])
                            self.call('ui_setting_mode_flag_set',entry)
                        before = len(applied)
                        self.call('x70_qfn_context',1,menu,0,setting,0)
                        self.call('x70_mod_setting_apply',setting,index)
                        self.assertEqual(self.call('x70_mod_setting_current',setting),index)
                        self.assertEqual(len(applied),before)
                        self.call('x70_qfn_context',2,menu,0x1f if accept else 0x1c,setting,accept)
                        self.call('x70_qfn_context',2,menu,0x1f,setting,1)
                        self.assertEqual(len(applied),before+accept)
                        if accept:
                            expected = ((value['mode_setting'],value['mode_key']) if value.get('mode_setting')
                                        else ('drive',action['setting'],self.call('uicom_map_setting_code',action['setting'],value['apply_key'],0,1)) if action['source']=='drive'
                                        else (action['setting'],value['apply_key']))
                            self.assertEqual(applied[-1],expected)
            self.call('x70_qfn_q_assign',7,0)
        self.assertTrue(matched_action, action_id)

    def test_drive_saved_profile_codes_follow_the_real_stock_menu_converter(self):
        action = next(action for action in self.actions if action['id']=='drive')
        expected = [(0,0,0,None),(1,1,1,None),(7,7,6,None),(8,8,7,None),
                    (6,6,5,None),(9,9,8,None),(5,5,4,None),
                    (15<<16,15,15,0),(15<<16|1,15,15,1),(13,13,13,None)]
        self.assertEqual([value['key'] for value in action['values']],[key for key,_,_,_ in expected])
        pointer = self.symbols['qfn_stock_actions']+self.actions.index(action)*self.action_stride
        writes, applies = [], []
        saved, mode = [0], [0]
        self.f.h.stub(self.symbols['ui_setting_get_current_profile_value_forward'],
            lambda call:saved[0],label='Explicit Drive saved-profile storage')
        self.f.h.stub(self.symbols['ui_setting_current_value'],
            lambda call:mode[0],label='Explicit native Drive submode current value')
        self.f.h.stub(self.symbols['ui_setting_set_current_profile_value_forward'],
            lambda call:writes.append((call.arg(0),call.arg(1))) or 0,
            label='Explicit Drive profile write boundary')
        self.f.h.stub(self.symbols['ui_apply_setting'],
            lambda call:applies.append((call.arg(0),call.arg(1))) or 0,
            label='Explicit native Drive submode Apply boundary')
        for name in ('ui_select_record_action_with_setting_override','ui_record_mode_from_command',
                     'ui_prepare_record_mode_settings'):
            self.f.h.stub(self.symbols[name],lambda call:0,
                label='Explicit Drive mode preparation boundary: '+name)
        for value,(key,category,profile,variant) in zip(action['values'],expected):
            with self.subTest(menu_key=key,profile=profile):
                self.assertEqual(self.call('uicom_map_setting_code',action['setting'],category,0,1),profile)
                saved[0],mode[0] = profile,variant or 0
                self.assertEqual(self.call('qfn_stock_drive_current',pointer),key)
                self.call('qfn_stock_drive_apply',pointer,key)
                if variant is not None:
                    self.assertEqual(applies[-1],(value['mode_setting'],variant))
                else:
                    self.assertEqual(writes[-1],(action['setting'],profile))

    def test_physical_positions_remain_selectable_when_numeric_editing_is_unavailable(self):
        queries = []
        self.f.h.stub(self.symbols['ui_setting_availability'],
            lambda context: queries.append((context.arg(0),context.arg(1))) or 3,
            label='Explicit stock value-editing gate: unavailable in this isolated test')
        for action in self.actions:
            if action['source'] != 'dial':
                continue
            owner = self.symbols['qfn_stock_'+action['id']]
            setting = self.call('x70_mod_setting_id_for_owner',owner)
            for index in range(len(action['values'])):
                with self.subTest(control=action['control'],value=index):
                    self.assertEqual(self.call('x70_mod_setting_availability',setting,index),0)
            self.assertEqual(self.call('x70_mod_setting_availability',setting,len(action['values'])),3)
        self.assertEqual(queries,[])
        # Ordinary menu choices still obey their stock value gate.
        menu = next(action for action in self.actions if action['id']=='sharpness')
        setting = self.call('x70_mod_setting_id_for_owner',self.symbols['qfn_stock_sharpness'])
        self.assertEqual(self.call('x70_mod_setting_availability',setting,0),2)
        self.assertEqual(queries,[(menu['setting'],menu['values'][0]['apply_key'])])

    def test_iso_current_retains_auto_profile_keys_with_real_stock_translation(self):
        # Isolate storage and forced-mode policy only. The actual saved-code
        # decoder, ISO preference flags and the adapter all execute stock ARM.
        self.f.put(self.symbols['ui_input_settings'], 0x21)
        self.iso_profile = 0

        def read_profile(call):
            self.assertEqual(call.arg(0), 0x1db)
            return self.iso_profile

        self.f.h.stub(self.symbols['ui_setting_get_current_profile_value_forward'],
                      read_profile, label='Explicit saved ISO profile storage for mode 0x21')
        self.f.h.stub(generator.stock_choices.discover.Firmware('x70-110').symbol('ui_record_mode_with_forced_override'),
                      lambda call: call.arg(0), label='Explicit absence of a forced record-mode override')
        for key in (8, 28, 29, 30):
            with self.subTest(stock_key=key):
                self.iso_profile = self.call('uicom_map_setting_code', 0x1d9, key, 0, 1)
                self.assertEqual(self.call('qfn_stock_iso_current', 0), key)

    def test_physical_walkthrough_observations_match_stock_numeric_routines(self):
        stock = generator.stock_choices.inputs('x70-110')
        observation = stock.json(stock.entry['walkthrough']['path'])['observation']
        for number, code in observation['shutter_numeric_codes'].items():
            with self.subTest(number=number):
                actual = self.f.call(stock.symbol('configuration_encode_numeric_setting'),(int(number),))
                self.assertEqual(actual,code)
        aperture = next(action for action in self.actions if action['id'] == 'aperture')
        for index, value in enumerate(aperture['values'][1:],1):
            with self.subTest(aperture=value['number']):
                step = self.f.call(stock.symbol('device_initialize_wrapper'),(value['number'],))
                self.assertEqual(step,len(aperture['values'])-index)
        self.f.call(stock.symbol('ui_input_set_shutter_speed'),(53,))
        self.assertEqual(self.word(observation['shutter_speed']),53)
        self.f.call(stock.symbol('ui_input_set_uba_keep_fnumber_step_a'),(14,))
        self.assertEqual(self.f.h.read(observation['aperture_step'],1),b'\x0e')

    def test_stock_absolute_position_request_carries_absolute_execution_mode(self):
        # Stock 0x1043a68 takes operation 0x15 for a physical position.
        # Execute its real request builder and ui_set_execution, without
        # substituting the execution context we need the adapter to supply.
        self.f.put(self.symbols['ui_input_settings']+0xf0,0)
        stock = generator.stock_choices.inputs('x70-110')
        self.f.call(stock.symbol('ui_submit_focus_direction_step'),(0x15,))
        context = self.f.h.read(self.symbols['frame_policy']+0xc0dc,20)
        self.assertEqual(struct.unpack('<5I',context),(0x1e,0x286,0,0,1))

    def test_catalog_dials_move_real_flags_before_stock_apply(self):
        applies = []
        execution_mode = self.symbols['frame_policy']+0xc0ec
        self.f.put(execution_mode, 0x5a)
        def apply(call):
            applies.append((call.arg(0),call.arg(1),call.u32(execution_mode)))
            return 0
        self.f.h.stub(self.symbols['ui_apply_setting'], apply,
            label='Explicit stock Apply boundary after generic absolute physical-key preparation')
        dials = [action for action in self.actions if action['source']=='dial']
        self.assertEqual({action['control'] for action in dials},
                         {'exposure_compensation_dial','shutter_speed_dial','aperture_ring','focus_mode_selector'})
        for action in dials:
            pointer = self.symbols['qfn_stock_actions']+self.actions.index(action)*self.action_stride
            for value in action['values']:
                with self.subTest(control=action['control'],key=value['key']):
                    self.call('qfn_stock_apply',pointer,value['key'])
                    self.assertEqual(applies[-1],(action['setting'],value['apply_key'],1))
                    self.assertEqual(self.word(execution_mode),0x5a)
                    self.assertEqual(self.call('qfn_stock_dial_current',pointer),value['key'])
                    for candidate in action['values']:
                        self.assertEqual(self.call('ui_setting_mode_flag_is_set',candidate['flag']),
                                         int(candidate['key']==value['key']))
                    if action['id']=='exposure_compensation':
                        signed=self.f.call(0x905d98)
                        self.assertEqual(signed,round(value['number']*3)&0xffffffff)


def _receiver_action_case(action_id, menu):
    def test_case(self):
        self.assert_receiver_applies_each_value(menu, action_id)
    return test_case


for action in STOCK_ACTIONS:
    surfaces = added_surfaces(STOCK_INPUTS, action)
    menus = [('fn', FN_MENU)]
    # OPEN PICKER uses the choice receiver even when Fn assignment is native.
    if 'q' in surfaces:
        menus.append(('q', Q_MENU))
    for menu_name, menu in menus:
        action_name = action['id'].replace('-', '_')
        test_name = f'test_every_value_stages_cancels_and_commits_once_in_{menu_name}_{action_name}'
        receiver_method = _receiver_action_case(action['id'], menu)
        receiver_method.__name__ = test_name
        setattr(StockActionsTests, test_name, receiver_method)


if __name__ == '__main__':
    unittest.main()
