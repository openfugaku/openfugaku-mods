"""Opt-in Q/Fn receivers in Rust FirmwareHarness; adapters are explicit.

UI admission is not inferred from these API tests. Every receiver call has
native access probes for full backup images, unchanged content hashes and
coverage excluding backup/slot/flash routines. Stock controller adapters are
separate boundary tests, with stock RAM snapshot copies permitted.
"""
from hashlib import sha256
import json
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile
LIB=Path(__file__).resolve().parents[1]
ROOT=LIB.parents[3]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.core_devices import system_timers
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from fujimod.emulator.registers import NAMES
from decomp.mods.lib.tests import shared_words
IMAGES=(0xbe0a00,0xc9bef0,0xc9d5fc,0xd08358)
RANGES=[(b,b+0x170c) for b in IMAGES]
FORBIDDEN={0x949e54,0x8b64f8,0x8a3830,0x8aabb4,0x8a37c0,0x8b5de8}
CALLEE_SAVED=tuple(n for n in NAMES if n in ('r4','r5','r6','r7','r8','r9','r10','r11'))

class QFnTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build=modtest.runtime(LIB/'tests/qfn-fixture')
        cls.manifest=modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as f:
            symbols=list(ELFFile(f).get_section_by_name('.symtab').iter_symbols())
            cls.symbols={s.name:s['st_value'] for s in symbols}
            cls.name_stride=next(s['st_size'] for s in symbols if s.name=='qfn_fixture_names')//4
    def setUp(self):
        self.start_fixture()
    def start_fixture(self,prefix=0):
        payloads=[]
        for r in self.manifest['regions']:
            raw=(self.build/r['file']).read_bytes();self.assertEqual(sha256(raw).hexdigest(),r['sha256'])
            payloads.append((int(r['address'],16),raw))
        self.h=FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0','section4','section5','overlay48'),payloads=payloads,
            ram_fixture=((0xc90900,bytes(0x136c)),(0xcbd798,b'\x05')),patches=shared_words.patches(self.manifest['words'], ('kernel0','section4','section5','overlay48')))
        self.h.attach(system_timers())
        self.receipts=[]
        self.call('qfn_fixture_init_with_prefix' if prefix else 'qfn_fixture_init')
        self.assertEqual(self.var('qfn_fixture_init_status'),0)
        self.receipts.clear()
        self.before=self.hashes()
        self.id=self.var('qfn_fixture_runtime_id')
        self.owner=self.call('qfn_fixture_owner_address')
    def hashes(self):return {hex(b):sha256(self.h.read(b,0x170c)).hexdigest() for b in IMAGES}
    def call(self,name,*args,stock=False):
        self.h.board.native.memory_watch_begin(RANGES,limit=100000)
        try:
            r=self.h.call(self.symbols.get(name,name),args,max_instructions=1_000_000,record_stores=True,
                coverage=True,registers={n:0x12345678 for n in CALLEE_SAVED})
            probe=self.h.board.native.memory_watch_state()
        finally:self.h.board.native.memory_watch_end()
        self.receipts.append(dict(result=r,access=probe,stock_controller_boundary=stock))
        self.assertTrue(r['returned'],r['failure']);self.assertIsNone(r['failure'])
        self.assertIsNone(probe['violation'])
        for n in CALLEE_SAVED:self.assertEqual(r['registers'][n],0x12345678)
        self.assertFalse(set(r['executed'])&({0x949e54,0x8b64f8} if stock else FORBIDDEN))
        for a in probe['records']:
            if not a['source'].startswith('cpu-'):continue
            if not stock:self.fail('Mod receiver accessed backup image: '+str(a))
        return r['return_value']
    def var(self,n):return int.from_bytes(self.h.read(self.symbols[n],4),'little')
    def context(self,stage=1,menu=0xad,kind=0x1f,setting=None,accept=0):
        self.call('x70_qfn_context',stage,menu,kind,self.id if setting is None else setting,accept)
    def staged(self):
        p=self.h.alloc(4);self.assertEqual(self.call('x70_qfn_current',self.id,p),1)
        return int.from_bytes(self.h.read(p,4),'little')
    def test_library_owns_stock_controller_notifications(self):
        sites={w['name']:w for w in self.manifest['words']
               if w['name'].startswith('x70_qfn_controller_')}
        self.assertEqual(set(sites),{'x70_qfn_controller_open','x70_qfn_controller_close',
                                     'x70_qfn_controller_snapshot'})
        for name,word in sites.items():
            self.assertEqual(word['mod'],'lib-resources/qfn')
            self.assertEqual(sum(w['address']==word['address'] for w in self.manifest['words']),1)
        self.assertEqual(int(sites['x70_qfn_controller_close']['address'],16),0x10803ec)
        self.assertEqual(int(sites['x70_qfn_controller_open']['address'],16),0x10804d0)

    def test_preview_cancel_exact_and_repeat_close_inert(self):
        self.context();self.call('qfn_fixture_apply',self.id,0)
        self.assertEqual((self.var('qfn_fixture_value'),self.var('qfn_fixture_effect'),self.staged()),(1,0,0))
        self.context(2,accept=0);self.context(2,accept=1)
        self.assertEqual((self.var('qfn_fixture_value'),self.var('qfn_fixture_effect')),(1,1))
        self.assertEqual(self.var('qfn_fixture_commits'),0)
        self.assertEqual(self.var('qfn_fixture_restores'),1)
        self.assertEqual(self.before,self.hashes())
    def test_q_assignment_editing_keeps_the_value_preview_and_restores_its_guard(self):
        self.context();self.call('qfn_fixture_apply',self.id,0)
        self.assertEqual(self.call('x70_qfn_q_assign',3,0),0xffffffff)
        self.assertEqual(self.call('x70_qfn_q_edit_begin'),0)
        self.assertEqual(self.call('x70_qfn_q_edit_begin'),0xffffffff)
        self.assertEqual(self.call('x70_qfn_q_assign',3,0),0)
        self.assertEqual(self.call('x70_qfn_q_assign',3,self.owner),0)
        self.call('x70_qfn_q_edit_end')
        self.assertEqual(self.call('x70_qfn_q_assign',3,0),0xffffffff)
        self.assertEqual((self.staged(),self.var('qfn_fixture_commits')),(0,0))
        self.context(2,accept=0)
        self.assertEqual((self.var('qfn_fixture_value'),self.var('qfn_fixture_effect')),(1,1))
        self.assertEqual(self.before,self.hashes())
    def test_new_q_assignment_joins_the_existing_cancel_and_accept_transaction(self):
        second=self.call('qfn_fixture_register_second')
        self.assertNotEqual(second,0)
        self.assertNotEqual(second,self.id)
        owner=self.symbols['qfn_fixture_second_setting']
        value=self.h.alloc(4)
        self.context()
        self.assertEqual(self.call('x70_qfn_current',second,value),0)
        self.assertEqual(self.call('x70_qfn_q_edit_begin'),0)
        self.assertEqual(self.call('x70_qfn_q_assign',4,owner),0)
        self.assertEqual(self.call('x70_qfn_current',second,value),1)
        self.call('qfn_fixture_apply',second,0)
        self.call('x70_qfn_q_edit_end')
        self.assertEqual(self.var('qfn_fixture_value'),1)
        self.context(2,accept=0)
        self.assertEqual((self.var('qfn_fixture_value'),self.var('qfn_fixture_effect')),(1,1))
        self.assertEqual(self.call('x70_qfn_q_assigned',4),owner)
        self.context();self.call('qfn_fixture_apply',second,0);self.context(2,accept=1)
        self.assertEqual((self.var('qfn_fixture_value'),self.var('qfn_fixture_commits')),(0,1))
        self.assertEqual(self.before,self.hashes())
    def test_fn_transaction_refuses_q_assignment_editing(self):
        self.context(menu=0x9f)
        self.assertEqual(self.call('x70_qfn_q_edit_begin'),0xffffffff)
        self.assertEqual(self.call('x70_qfn_q_assign',3,0),0xffffffff)
        self.context(2,menu=0x9f,accept=0)
    def test_native_only_q_layout_can_enroll_its_first_mod_during_assignment_editing(self):
        self.assertEqual(self.call('x70_qfn_q_assign',3,0),0)
        self.context()
        self.assertEqual(self.call('x70_qfn_q_edit_begin'),0)
        self.assertEqual(self.call('x70_qfn_q_assign',4,self.owner),0)
        self.call('qfn_fixture_apply',self.id,0)
        self.assertEqual(self.staged(),0)
        self.call('x70_qfn_q_edit_end');self.context(2,accept=0)
        self.assertEqual((self.var('qfn_fixture_value'),self.var('qfn_fixture_effect')),(1,1))
        self.assertEqual(self.before,self.hashes())
    def test_set_once_and_direct_apply_outside_session(self):
        self.context();self.call('qfn_fixture_apply',self.id,0);self.call('qfn_fixture_apply',self.id,0)
        self.context(2,accept=1);self.context(2,accept=1)
        self.assertEqual(self.var('qfn_fixture_commits'),1)
        self.assertEqual(self.var('qfn_fixture_previews'),1)
        self.assertEqual(self.var('qfn_fixture_value'),0)
        self.call('qfn_fixture_apply',self.id,1)
        self.assertEqual(self.var('qfn_fixture_commits'),2)
        self.assertEqual(self.before,self.hashes())
    def test_cancel_kinds_override_accept_and_unrelated_close(self):
        for kind in (0x1c,0x1e):
            self.context();self.call('qfn_fixture_apply',self.id,0)
            self.context(2,menu=0x9f,accept=1);self.assertEqual(self.staged(),0)
            self.context(2,kind=kind,accept=1)
        self.assertEqual(self.var('qfn_fixture_value'),1)
        self.assertEqual(self.var('qfn_fixture_commits'),0)
    def test_snapshot_restore_and_changed_availability(self):
        self.context();self.call('qfn_fixture_apply',self.id,0)
        self.call('x70_qfn_snapshot',0x50,self.id);self.assertEqual(self.staged(),0)
        self.call('x70_qfn_snapshot',0x51,self.id+1);self.assertEqual(self.staged(),0)
        self.call('x70_qfn_snapshot',0x51,0);self.assertEqual(self.staged(),1)
        self.context(2,accept=1);self.assertEqual(self.var('qfn_fixture_commits'),0)
        self.context();self.call('qfn_fixture_apply',self.id,0);self.call('qfn_fixture_disable',1)
        self.context(2,accept=1);self.assertEqual(self.var('qfn_fixture_effect'),1)
        self.assertEqual(self.var('qfn_fixture_commits'),0)
    def test_invalid_disabled_hidden_and_fn_session(self):
        self.context(menu=0x9f)
        for k in (2,3,7):self.assertEqual(self.call('x70_qfn_apply',self.id,k),1)
        self.assertEqual(self.staged(),1)
        self.assertEqual(self.call('x70_qfn_apply',self.id+1,0),0)
        self.call('qfn_fixture_apply',self.id,0)
        self.context(2,menu=0x9f,accept=1)
        self.assertEqual(self.var('qfn_fixture_commits'),1)
    def test_stock_fn_context_cancel_boundary(self):
        self.call('x70_qfn_controller_open',1,0x9f,0x1f,self.id,stock=True)
        self.call('qfn_fixture_apply',self.id,0)
        self.assertEqual(self.staged(),0)
        self.call('x70_qfn_controller_close',2,0x9f,0x1c,self.id,stock=True)
        self.assertEqual(self.var('qfn_fixture_effect'),1)
        self.assertEqual(self.var('qfn_fixture_commits'),0)
        self.assertTrue(any(0x107fdd8 in r['result']['executed'] for r in self.receipts))
        self.assertEqual(self.before,self.hashes())

    def test_stock_q_exit_without_set_commits_but_cancel_still_restores(self):
        for mode,kind,commits in ((7,0x1f,1),(49,0x1f,1),(1,0x1f,1),(0,0x1f,1),
                                  (9,0x1f,0),(7,0x1c,0),(7,0x1e,0)):
            with self.subTest(mode=mode,kind=kind):
                self.start_fixture()
                self.h.write(self.symbols['frame_policy'],struct.pack('<I',mode))
                self.context()
                self.call('qfn_fixture_apply',self.id,0)
                self.call('x70_qfn_controller_close',2,0xad,kind,self.id,stock=True)
                self.assertEqual(self.var('qfn_fixture_commits'),commits)
                self.assertEqual(self.var('qfn_fixture_effect'),0 if commits else 1)
                self.assertEqual(self.before,self.hashes())

    def test_stock_fn_exit_without_set_keeps_entry_value(self):
        self.h.write(self.symbols['frame_policy'],struct.pack('<I',7))
        self.context(menu=0x9f)
        self.call('qfn_fixture_apply',self.id,0)
        self.call('x70_qfn_controller_close',2,0x9f,0x1f,self.id,stock=True)
        self.assertEqual(self.var('qfn_fixture_commits'),0)
        self.assertEqual(self.var('qfn_fixture_effect'),1)
        self.assertEqual(self.before,self.hashes())

    def test_assignment_ram_map_and_registration_failures(self):
        self.assertEqual(self.call('x70_qfn_register',self.symbols['qfn_fixture_binding']),0xffffffff)
        self.assertEqual(self.call('x70_qfn_register',0),0xffffffff)
        self.assertEqual(self.call('x70_qfn_assign',5,self.owner),0)
        self.assertEqual(self.call('x70_qfn_assigned',5),self.owner)
        for button,id in ((8,self.owner),(5,self.owner+4),(5,self.id),(5,0x26)):
            self.assertEqual(self.call('x70_qfn_assign',button,id),0xffffffff)
        self.context();self.assertEqual(self.call('x70_qfn_assign',5,0),0xffffffff)
        self.context(2);self.assertEqual(self.call('x70_qfn_assign',5,0),0)
        self.assertEqual(self.call('x70_qfn_assigned',5),0)
        self.assertEqual(self.before,self.hashes())
    def test_registered_setting_exposes_generic_action(self):
        action=self.call('qfn_fixture_action')
        self.assertEqual(action,self.symbols['qfn_fixture_binding'])
        self.assertEqual(self.call('action_count',action),4)
        self.assertEqual(self.call('action_key',action,1),1)
        self.assertEqual(self.call('action_current',action),1)
        self.assertEqual(self.call('action_index',action,2),2)
        self.assertEqual(self.call('action_allowed',action,0),1)
        self.assertEqual(self.call('action_allowed',action,2),0)
        self.assertEqual(self.call('action_allowed',action,3),0)
        name=self.call('action_name',action,1)
        self.assertEqual(self.h.read(name,2),b'1\0')
        self.assertEqual(self.before,self.hashes())
    def test_volatile_assignment_preserves_saved_projection_and_save_generation(self):
        with (self.build/'mods.elf').open('rb') as stream:
            sizes={s.name:s['st_size'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        names=('function_assignments','function_settings')
        before={n:self.h.read(self.symbols[n],sizes[n]) for n in names}
        self.assertEqual(self.call('x70_qfn_assign_volatile',5,self.owner),0)
        self.assertEqual(self.call('x70_qfn_assigned',5),self.owner)
        self.assertEqual(self.call('x70_qfn_assign_volatile',8,self.owner),0xffffffff)
        self.assertEqual(self.call('x70_qfn_assigned',5),self.owner)
        self.assertEqual(self.call('x70_qfn_assign_volatile',5,0),0)
        self.assertEqual(self.call('x70_qfn_assigned',5),0)
        self.assertEqual(before,{n:self.h.read(self.symbols[n],sizes[n]) for n in names})

    def test_fn_activation_reads_owned_map_and_passes_unowned_reads(self):
        # Actual ARM selector reader reaches the call dispatch at 1041998.
        # This proves the read, not stock's later option-switch admission.
        stock=self.call('ui_apply_setting_from_selector',5,stock=True)
        self.assertEqual(self.call('x70_qfn_assign',5,self.owner),0)
        self.assertEqual(self.call('ui_apply_setting_from_selector',5),self.id)
        self.assertIn(0x1041998,self.receipts[-1]['result']['executed'])
        self.assertEqual(self.call('x70_qfn_fn_assignment_read',0x197,0),self.id)
        self.assertEqual(self.call('x70_qfn_fn_assignment_read',0x197,1,stock=True),stock)
        self.assertEqual(self.call('x70_qfn_assign',5,0),0)
        self.assertEqual(self.call('ui_apply_setting_from_selector',5,stock=True),stock)
        self.assertEqual(self.before,self.hashes())
    def test_saved_identity_resolves_after_runtime_token_changes(self):
        name=b'qfn_fixture_range\0'
        copied=self.h.alloc(len(name),data=name)
        self.assertEqual(self.call('x70_qfn_assign_name',5,copied),0)
        saved=self.call('x70_qfn_assigned_name',5)
        self.assertEqual(self.h.read(saved,len(name)),name)
        old_id=self.id;first_calls=self.receipts
        # Independent boot with another declaration registered first. The
        # persisted name is identical, but the assigned runtime token differs.
        self.start_fixture(prefix=1)
        self.receipts=first_calls+self.receipts
        self.assertNotEqual(self.id,old_id)
        copied=self.h.alloc(len(name),data=name)
        self.assertEqual(self.call('x70_qfn_assign_name',5,copied),0)
        self.assertEqual(self.call('x70_qfn_assigned',5),self.owner)
        self.assertEqual(self.call('ui_apply_setting_from_selector',5),self.id)
        self.assertEqual(self.call('x70_qfn_q_assign',3,0),0)
        self.assertEqual(self.call('x70_qfn_q_assign_name',3,copied),0)
        self.assertEqual(self.call('x70_qfn_q_assigned',3),self.owner)
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['q_assigned']+3*4,4),'little'),self.symbols['qfn_fixture_binding'])
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['assigned']+5*4,4),'little'),self.symbols['qfn_fixture_binding'])
        self.assertEqual(self.h.read(self.call('x70_qfn_q_assigned_name',3),len(name)),name)
        unknown=self.h.alloc(8,data=b'missing\0')
        self.assertEqual(self.call('x70_qfn_q_assign_name',3,unknown),0xffffffff)
        self.assertEqual(self.call('x70_qfn_assign_name',5,unknown),0xffffffff)
        self.assertEqual(self.call('x70_qfn_q_assign',3,old_id),0xffffffff)
        self.call('ui_rebuild_custom_setting_menu',stock=True)
        p=self.h.alloc(24);self.call(0xf5a22c,0xad,3,p,stock=True)
        self.assertEqual(struct.unpack('<6I',self.h.read(p,24))[1:4],(self.id,214,1))
        self.assertEqual(self.before,self.hashes())
    def test_second_fn_read_before_native_operation_switch(self):
        self.assertEqual(self.call('x70_qfn_assign',5,self.owner),0)
        # Physical selector 5 is an explicit constructor RAM fixture.
        self.h.stop_at(0x10745f0,label='after Fn assignment read, before native operation switch')
        self.h.board.native.memory_watch_begin(RANGES,limit=100000)
        try:
            result=self.h.call(0x10745cc,max_instructions=10000,record_stores=True,coverage=True)
            probe=self.h.board.native.memory_watch_state()
        finally:self.h.board.native.memory_watch_end()
        self.receipts.append(dict(result=result,access=probe,stock_controller_boundary=False,
            limit='Ends before native switch; does not assert mod Fn UI admission'))
        self.assertIsNone(result['failure'])
        self.assertFalse(result['returned'])
        self.assertEqual(result['stopped_at'],0x10745f0)
        self.assertEqual(result['registers']['r0'],self.id)
        self.assertIn(0x10745ec,result['executed'])
        self.assertIsNone(probe['violation'])
        self.assertFalse(probe['records'])
        self.assertFalse(set(result['executed'])&FORBIDDEN)
        self.assertEqual(self.before,self.hashes())
    def test_q_catalog_and_codes_preserve_stock_and_fail_atomically(self):
        c=self.symbols['qfn_fixture_q_catalog_children'];r=self.symbols['qfn_fixture_q_catalog_records']
        table=self.symbols['qfn_fixture_q_codes']
        self.assertEqual(self.h.read(table,214*16),self.h.read(0xa72404,214*16))
        self.assertEqual(self.h.read(c,29*8),self.h.read(0xa9f210,29*8))
        self.assertEqual(self.h.read(r,29*32),self.h.read(0xa809e4,29*32))
        original=self.h.read(table,256*16)
        self.assertEqual(self.call('x70_qfn_q_codes',0xa72404,214,table,215),0xffffffff)
        self.assertEqual(self.h.read(table,256*16),original)
        self.assertEqual(self.call(0x8a1638,5,self.id,1,0),214)
        self.assertEqual(self.call(0x8a1638,5,214,0,1),self.id)
        self.assertEqual(struct.unpack('<4I',self.h.read(table+214*16,16)),(self.id,0x7ffffffe,0x7ffffffe,0x7ffffffe))

    def test_stock_rebuild_yields_mod_tile_at_layout_read(self):
        # Original ARM loop, not a post-rebuild replacement. Unowned slots
        # read the real zeroed stock fixture; only slot 3 returns a mod token.
        self.call('ui_rebuild_custom_setting_menu',stock=True)
        p=self.h.alloc(24);self.call(0xf5a22c,0xad,3,p,stock=True)
        words=struct.unpack('<6I',self.h.read(p,24))
        self.assertEqual(words[1:4],(self.id,214,1))
        for i in range(16):
            if i==3:continue
            self.call(0xf5a22c,0xad,i,p,stock=True)
            self.assertEqual(struct.unpack('<6I',self.h.read(p,24))[1],0x26)
        self.assertEqual(self.before,self.hashes())
        self.assertEqual(self.call('x70_qfn_q_assign',3,0),0)
        self.call('ui_rebuild_custom_setting_menu',stock=True)
        self.call(0xf5a22c,0xad,3,p,stock=True)
        self.assertEqual(struct.unpack('<6I',self.h.read(p,24))[1],0x26)
        self.assertEqual(self.before,self.hashes())

    def test_q_title_resource_is_independent_of_the_fn_label(self):
        address=self.call('qfn_fixture_q_title_address')
        self.h.replace_payload(address,struct.pack('<I',0x9c8),
            reason='explicit complete native Q title resource before catalog construction')
        children=self.symbols['qfn_fixture_q_catalog_children']
        records=self.symbols['qfn_fixture_q_catalog_records']
        # The live node is table-bound; reconstruct its verified stock inputs.
        stock_node=bytearray(self.h.read(0xa9c77c,36))
        struct.pack_into('<2I',stock_node,24,0xa9f210,0xa809e4)
        stock=self.h.alloc(36,data=stock_node)
        count=self.call('x70_qfn_q_catalog',stock,214,children,records,50)
        self.assertEqual(struct.unpack('<2I',self.h.read(records+(count-1)*32,8)),(0x9c8,0x9c8))
        self.assertEqual(self.call('x70_qfn_fn_choices',0xa95d4c,47,
            self.symbols['qfn_fixture_fn_children'],self.symbols['qfn_fixture_fn_records'],80),25)
        self.assertEqual(self.h.read(self.symbols['qfn_fixture_fn_records']+24*32+4,4),
            struct.pack('<I',self.symbols['qfn_fixture_label']))

    def test_appended_q_availability_uses_declaration_status_from_another_parent(self):
        self.h.replace_payload(self.call('qfn_fixture_parent_setting_address'),struct.pack('<I',0x26),
            reason='ordinary SELECT declaration parent, as in recipes; Q remains stock setting 5')
        self.assertEqual(self.call('ui_setting_availability',5,214,stock=True),0)
        self.call('qfn_fixture_disable',1)
        self.assertEqual(self.call('ui_setting_availability',5,214,stock=True),2)
        status=self.h.alloc(4,data=struct.pack('<I',0x12345678))
        for parent,key in ((5,213),(5,215),(0x26,214)):
            self.assertEqual(self.call('x70_qfn_catalog_availability',parent,key,status),0)
            self.assertEqual(self.h.read(status,4),struct.pack('<I',0x12345678))

    def test_stock_q_queries_mod_tile_current_and_resource(self):
        self.call('ui_rebuild_custom_setting_menu',stock=True)
        p=self.h.alloc(24)
        self.assertEqual(self.call(0xf5a22c,0xad,3,p,stock=True),1)
        words=struct.unpack('<6I',self.h.read(p,24))
        self.assertEqual(words[1:4],(self.id,214,1))
        self.assertEqual(self.call(0xf5a9f0,0xad,self.id,1,0,stock=True),
                         self.symbols['qfn_fixture_names']+self.name_stride)
        self.context();self.call('qfn_fixture_apply',self.id,0)
        self.call(0xf5a22c,0xad,3,p,stock=True)
        self.assertEqual(struct.unpack('<6I',self.h.read(p,24))[3],0)

    def test_q_records_do_not_repeat_popup_name(self):
        q=self.symbols['qfn_fixture_q_values'];regular=self.symbols['qfn_fixture_values']
        before=self.h.read(q,128)
        self.assertEqual(self.call('x70_qfn_choice_records',self.id,q,3),0xffffffff)
        self.assertEqual(self.h.read(q,128),before)
        for i in range(4):
            self.assertEqual(self.h.read(q+i*32,4),self.h.read(regular+i*32,4))
            self.assertEqual(self.h.read(q+i*32+4,28),bytes(28))
            self.assertNotEqual(self.h.read(regular+i*32+4,4),bytes(4))

    def test_fn_choices_preserve_native_operations_and_append_resource(self):
        # Stock uses the setting-192 template for the assignment option list;
        # the physical selector maps the live button to 192..199 separately.
        node=0xa95d4c
        c=self.symbols['qfn_fixture_fn_children'];r=self.symbols['qfn_fixture_fn_records']
        count=self.call('x70_qfn_fn_choices',node,47,c,r,80)
        self.assertLess(count,80);self.assertGreater(count,1)
        stock=self.h.read(node,36);sc,sr=struct.unpack_from('<2I',stock,24)
        self.assertEqual(self.h.read(c,(count-1)*8),self.h.read(sc,(count-1)*8))
        self.assertEqual(self.h.read(r,(count-1)*32),self.h.read(sr,(count-1)*32))
        self.assertEqual(int.from_bytes(self.h.read(c+(count-1)*8,4),'little'),47)
        self.assertEqual(int.from_bytes(self.h.read(r+(count-1)*32,4),'little'),0)
        self.assertEqual(int.from_bytes(self.h.read(r+(count-1)*32+4,4),'little'),self.symbols['qfn_fixture_label'])
        self.assertEqual(int.from_bytes(self.h.read(c+count*8,4),'little'),0x7ffffffe)
        table=self.symbols['qfn_fixture_fn_codes']
        self.assertEqual(self.call('x70_qfn_q_codes',0xa6e8a4,47,table,64),48)
        self.assertEqual(self.h.read(table,47*16),self.h.read(0xa6e8a4,47*16))
        self.h.data_override(0xb55580+0x192*4,struct.pack('<I',table),
            'Fn converter test: opt-in expanded code data, no native assignment writer enabled')
        self.assertEqual(self.call(0x8a1638,0x192,self.id,1,0),47)
        self.assertEqual(self.call(0x8a1638,0x192,47,0,1),self.id)

if __name__=='__main__':unittest.main()
