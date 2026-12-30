"""Direct Fn actions execute at native activation; reads and Q keep their semantics."""
from hashlib import sha256
import json
from pathlib import Path
import struct
import unittest
import pytest
from elftools.elf.elffile import ELFFile

LIB=Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture


class FnActionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB / 'tests/fn-action-fixture')
        cls.symbols=modtest.mod.build.read_symbols('app')
        with (cls.build/'mods.elf').open('rb') as stream:
            symbols = list(ELFFile(stream).get_section_by_name('.symtab').iter_symbols())
            cls.symbols.update({s.name:s['st_value'] for s in symbols})
            cls.catalog_capacities = {s['st_value']: s['st_size'] // 8 for s in symbols
                                      if s.name in ('q_children', 'fn_children')}

    def setUp(self):
        self.f=NativeFixture(self.build,extra_sections=('overlay4a',))
        for init in self.f.manifest['inits']:
            if init['stage']=='overlays': self.f.call(int(init['address'],16))
        self.assertEqual(self.var('fn_action_init_status'),0)
        self.assertEqual(self.var('x70_menu_status'),0)
        self.protected=(0xbe0a00,0xc9bef0,0xc9d5fc,0xd08358)
        self.before=[sha256(self.f.h.read(p,0x170c)).hexdigest() for p in self.protected]
        self.f.put(0xcbd798,5) # declared physical Fn selector
        self.f.h.stop_at(0x10704bc,label='A direct Fn action must not request a stock menu')

    def tearDown(self):
        self.assertEqual(self.before,[sha256(self.f.h.read(p,0x170c)).hexdigest() for p in self.protected])

    def call(self,name,*args):
        result=self.f.call(self.symbols.get(name,name),args,coverage=True)
        self.assertTrue(self.f.results[-1]['harness']['returned'])
        return result
    def var(self,name):return self.f.get(self.symbols[name])
    def assign(self,name):
        self.assertEqual(self.call('x70_qfn_assign',5,self.symbols[name]),0)
        return self.call('x70_menu_item_setting',self.symbols[name])

    def catalog_children(self, children, capacity):
        rows = []
        for key, node in struct.iter_unpack('<2I', self.f.h.read(children, capacity * 8)):
            if key == 0x7ffffffe:
                self.assertEqual(node, 0)
                return rows
            rows.append((key, node))
        self.fail('Missing Q/Fn catalog sentinel')

    def fixture_fn_keys(self):
        keys = [self.call('x70_qfn_fn_key',47,self.symbols[name])
                for name in ('fn_action_only', 'fn_action_choices', 'fn_action_popup')]
        self.assertGreaterEqual(keys[0],47)
        self.assertEqual(keys,list(range(keys[0],keys[0]+3)))
        return keys

    def test_fn_only_action_needs_no_popup_and_runs_only_at_activation(self):
        setting=self.assign('fn_action_only')
        self.assertEqual(self.call('x70_menu_item_node',self.symbols['fn_action_only']),0)
        for _ in range(3):self.assertEqual(self.call('x70_qfn_fn_assignment_read',0x197,0),setting)
        self.assertEqual(self.var('fn_action_calls'),0)
        self.call('ui_apply_selected_record_color_effect') # actual stock switch -> hooked request
        self.assertEqual(self.var('fn_action_calls'),1)
        self.assertEqual(self.var('fn_action_effect'),7)
        self.assertEqual(self.var('fn_action_owner'),self.symbols['fn_action_only'])
        self.assertEqual(self.f.get(0xc91c68),0)
        self.assertNotIn(0x10704bc,self.f.results[-1]['harness']['executed'])
        # Native operation is one press; a new operation runs once again.
        self.call('ui_apply_selected_record_color_effect')
        self.assertEqual(self.var('fn_action_calls'),2)

    def test_pending_action_is_consumed_once(self):
        self.assign('fn_action_only')
        self.call('x70_qfn_fn_assignment_read',0x197,0)
        self.call('x70_qfn_fn_request',0x85)
        self.assertEqual(self.var('fn_action_calls'),1)
        result=self.f.h.call(self.symbols['x70_qfn_fn_request'],(0x85,),max_instructions=100000,record_stores=True)
        self.f.results.append(dict(entry='duplicate request',harness=result))
        self.assertIsNone(result['failure'])
        self.assertEqual(result['stopped_at'],0x10704bc)
        self.assertEqual(self.var('fn_action_calls'),1)

    def test_action_does_not_implicitly_select_a_choice(self):
        self.assign('fn_action_choices')
        self.call('ui_apply_selected_record_color_effect')
        self.assertEqual((self.var('fn_action_calls'),self.var('fn_action_effect')),(1,7))
        self.assertEqual(self.var('fn_action_value'),0)
        self.assertEqual(self.f.get(0xc91c68),0)

    def test_fn_only_action_is_absent_from_compact_q_catalog(self):
        only=self.symbols['fn_action_only'];both=self.symbols['fn_action_choices'];popup=self.symbols['fn_action_popup']
        self.assertEqual(self.call('x70_qfn_q_key',214,only),0x7ffffffe)
        self.assertEqual(self.call('x70_qfn_q_assign',0,only),0xffffffff)
        self.fixture_fn_keys()
        children=self.f.get(0xa9c77c+24)
        rows = self.catalog_children(children,self.catalog_capacities[children])
        stock = self.catalog_children(self.symbols['ui_qfn_catalog_children'],30)
        self.assertEqual(len(stock),29)
        self.assertEqual(rows[:len(stock)],stock)
        appended = rows[len(stock):]
        self.assertEqual([key for key,_ in appended],list(range(214,214+len(appended))))
        codes=self.f.get(self.symbols['ui_setting_code_tables']+5*4)
        settings = [self.call('x70_menu_item_setting',owner) for owner in (only,both,popup)]
        fixture_rows = []
        for key,node in appended:
            self.assertNotEqual(node,0)
            setting = self.f.get(node+8)
            self.assertEqual(self.f.get(codes+key*16),setting)
            if setting in settings:
                fixture_rows.append((key,setting))
        self.assertEqual([setting for _,setting in fixture_rows],settings[1:])
        self.assertEqual([self.call('x70_qfn_q_key',214,owner) for owner in (both,popup)],
                         [key for key,_ in fixture_rows])
        self.assertEqual(self.f.get(codes+(214+len(appended))*16),0xffff)

    def test_disabled_after_read_consumes_request_without_action_or_popup(self):
        self.assign('fn_action_only')
        self.call('x70_qfn_fn_assignment_read',0x197,0)
        self.call('fn_action_set_disabled',1)
        self.call('x70_qfn_fn_request',0x85)
        self.assertEqual(self.var('fn_action_calls'),0)
        self.assertEqual(self.f.get(0xc91c68),0)
        self.assertEqual(self.var('x70_qfn_fn_view'),0)

    def test_fn_placement_preserves_stock_records_keys_and_repeated_binds(self):
        def rows(node,capacity=None):
            children,records=self.f.get(node+24),self.f.get(node+28)
            if capacity is None:
                capacity=self.catalog_capacities[children]
            return [(key,self.f.h.read(records+i*32,32))
                    for i,(key,_) in enumerate(self.catalog_children(children,capacity))]
        stock=rows(self.symbols['ui_qfn_fn_assignment_node'],32)
        native=self.symbols['x70_qfn_native_assignment_node']
        owned=self.fixture_fn_keys()
        expected=[key for key,_ in stock]
        after_dof=expected.index(4)+1
        expected[after_dof:after_dof]=owned[:2]
        expected.append(owned[2])
        self.call('fn_action_place_after',0,5) # after native DOF key 4
        self.call('fn_action_place_after',1,5) # same anchor retains enrollment order
        self.call('fn_action_place_after',2,stock[-1][0]+1)
        for _ in range(2):
            self.assertEqual(self.call('x70_qfn_native_bind'),0)
            actual=rows(native)
            self.assertEqual([row for row in actual if row[0]<47],stock)
            keys=[key for key,_ in actual]
            appended=[key for key in keys if key>=47]
            self.assertEqual(sorted(appended),list(range(47,47+len(appended))))
            self.assertEqual([key for key in keys if key<47 or key in owned],expected)
            first=keys.index(owned[0])
            self.assertEqual(keys[first:first+2],owned[:2])
        before=rows(native)
        self.call('fn_action_place_after',0,1000)
        self.assertEqual(self.call('x70_qfn_native_bind'),0xffffffff)
        self.assertEqual(rows(native),before)

    def test_q_still_stages_and_commits_normal_choices_for_an_action_binding(self):
        owner=self.symbols['fn_action_choices'];setting=self.call('x70_menu_item_setting',owner)
        self.assertEqual(self.call('x70_qfn_q_assign',0,owner),0)
        self.call('x70_qfn_context',1,0xad,0x1f,setting,0)
        self.assertEqual(self.call('x70_qfn_apply',setting,1),1)
        self.assertEqual(self.var('fn_action_value'),0)
        self.call('x70_qfn_context',2,0xad,0x1f,setting,1)
        self.assertEqual(self.var('fn_action_value'),1)
        self.assertEqual(self.var('fn_action_calls'),0)



class DeclaredFnActionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build=modtest.runtime(LIB/'tests/fn-declared-fixture')
        cls.symbols=modtest.mod.build.read_symbols('app')
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})

    def setUp(self):
        self.f=NativeFixture(self.build)
        for init in self.f.manifest['inits']:
            if init['stage']=='overlays': self.f.call(int(init['address'],16))
        self.assertEqual(self.var('declared_init_status'),0)
        self.assertEqual(self.var('x70_qfn_actions_status'),0)
        self.f.put(0xcbd798,5)

    def call(self,name,*args):
        result=self.f.call(self.symbols.get(name,name),args,coverage=True)
        self.assertTrue(self.f.results[-1]['harness']['returned'])
        return result

    def var(self,name): return self.f.get(self.symbols[name])

    def assign(self,choice):
        owner=self.call('declared_owner',choice)
        self.assertNotEqual(owner,0)
        self.assertEqual(self.call('x70_qfn_assign',5,owner),0)
        return owner,self.call('declared_setting',choice)

    def test_declared_command_is_listed_and_runs_only_on_native_press(self):
        owner,setting=self.assign(0)
        self.assertEqual(self.call('x70_qfn_fn_key',47,owner),48)
        self.assertEqual(self.call('x70_qfn_q_key',214,owner),0x7ffffffe)
        for _ in range(3): self.assertEqual(self.call('x70_qfn_fn_assignment_read',0x197,0),setting)
        self.assertEqual(self.var('declared_calls'),0)
        self.call('ui_apply_selected_record_color_effect')
        self.assertEqual(self.var('declared_calls'),1)
        self.assertEqual(self.f.get(0xc91c68),0)
        self.call('ui_apply_selected_record_color_effect')
        self.assertEqual(self.var('declared_calls'),2)
        self.call('declared_disable')
        self.call('ui_apply_selected_record_color_effect')
        self.assertEqual(self.var('declared_calls'),2)

    def test_declared_choice_opens_native_picker_and_commits_option_key(self):
        owner,setting=self.assign(1)
        self.assertEqual(self.call('x70_mod_setting_availability',setting,0x7ffffffd),3)
        self.assertEqual(self.call('x70_qfn_fn_key',47,owner),47)
        self.assertEqual(self.call('x70_qfn_q_key',214,owner),0x7ffffffe)
        self.call('ui_apply_selected_record_color_effect')
        node=self.symbols['x70_qfn_fn_view']
        self.assertEqual(self.f.get(node+8),setting)
        children=self.f.get(node+24)
        self.assertEqual([self.f.get(children+8*i) for i in range(4)], [0x7ffffffd,0,1,0x7ffffffe])
        self.assertEqual(self.var('declared_value'),17)
        # Stock's profile writer stages the logical index; cancel restores it.
        self.f.put(0xc90900,node)
        self.f.put(0xc90908,1)
        self.f.put(0xc90918,4)
        self.f.put(0xc91c68,1)
        self.call('ui_apply_setting',setting,1)
        self.assertEqual(self.call('x70_mod_setting_current',setting),1)
        self.assertEqual(self.var('declared_value'),17)
        self.call('ui_menu_update_input_state',0x11,1,0x1c,setting)
        self.assertEqual(self.var('declared_value'),17)
        self.assertEqual(self.call('x70_mod_setting_current',setting),0)
        self.call('ui_apply_setting',setting,1)
        self.call('ui_menu_update_input_state',0x11,1,0x1f,setting)
        self.assertEqual(self.var('declared_value'),93)
        self.assertEqual(self.var('declared_calls'),0)

    def test_declared_q_choice_uses_q_artwork_and_option_keys(self):
        owner,setting=self.assign(2)
        self.assertEqual(self.call('x70_qfn_q_assign',0,owner),0)
        node=self.call('declared_q_node_address')
        self.assertNotEqual(node,0)
        self.assertEqual(self.f.get(node+12),7)
        children=self.f.get(node+24)
        records=self.f.get(node+28)
        self.assertEqual([self.f.get(children+8*i) for i in range(4)],
            [0x7ffffffd,0,1,0x7ffffffe])
        title=self.call('declared_q_title_resource')
        self.assertEqual(self.f.get(title+12),0x666)
        assignment_label=self.call('declared_assignment_label_resource')
        self.assertEqual(self.f.get(assignment_label+12),0x555)
        self.assertEqual([(self.f.get(records+row*32),self.f.get(records+row*32+4))
            for row in (1,2)],[(0x333,0),(0x444,0)])
        fn_node=self.call('declared_fn_node_address')
        self.assertNotEqual(fn_node,0)
        self.assertEqual(self.f.get(fn_node+12),7)
        fn_records=self.f.get(fn_node+28)
        self.assertNotEqual(fn_records,0)
        for row,(menu_icon,q_icon) in enumerate(((0x111,0x333),(0x222,0x444)),start=1):
            self.assertEqual(self.f.get(fn_records+row*32),q_icon)
            menu_text=self.f.get(fn_records+row*32+4)
            self.assertNotEqual(menu_text,0)
            self.assertEqual(self.f.get(menu_text+12),menu_icon)
            caption=self.call(self.f.get(menu_text+8),menu_text)
            self.assertEqual(self.f.h.read(caption,4 if row==1 else 5),
                b'LOW\0' if row==1 else b'HIGH\0')
        self.call('x70_qfn_context',1,0xad,0x1f,setting,0)
        self.assertEqual(self.call('x70_qfn_apply',setting,1),1)
        self.assertEqual(self.var('declared_q_value'),17)
        self.call('x70_qfn_context',2,0xad,0x1f,setting,1)
        self.assertEqual(self.var('declared_q_value'),93)

    def test_current_cache_refreshes_same_count_options_and_preserves_fn_words(self):
        owner,setting=self.assign(2)
        self.assertEqual(self.call('declared_prepare_fn'),0)

        fn_node=self.call('declared_fn_node_address')
        fn_records=self.f.get(fn_node+28)
        fn_words=[(self.f.get(fn_records+row*32+5*4),
                   self.f.get(fn_records+row*32+6*4)) for row in (1,2)]

        calls=self.var('declared_option_calls')
        self.assertEqual(self.call('x70_mod_setting_current',setting),0)
        # FM_Action_get reads the current option once; the binding cache avoids
        # a second full option walk to resolve the same nonsequential key.
        self.assertEqual(self.var('declared_option_calls')-calls,1)

        self.call('declared_revise_options')
        calls=self.var('declared_option_calls')
        self.assertEqual(self.call('x70_mod_setting_current',setting),1)
        # Two reads identify the new current key and two materialize the
        # same-count revision. No extra optionIndex scan follows them.
        self.assertEqual(self.var('declared_option_calls')-calls,4)

        q_node=self.call('declared_q_node_address')
        q_records=self.f.get(q_node+28)
        self.assertEqual([self.f.get(q_records+row*32) for row in (1,2)],
                         [0x999,0xaaa])
        self.assertEqual([(self.f.get(fn_records+row*32+5*4),
                           self.f.get(fn_records+row*32+6*4)) for row in (1,2)],
                         fn_words)

        self.call('declared_set_q_value',71)
        calls=self.var('declared_option_calls')
        self.assertEqual(self.call('x70_mod_setting_current',setting),0)
        self.assertEqual(self.var('declared_option_calls')-calls,1)

if __name__=='__main__':unittest.main(verbosity=2)
