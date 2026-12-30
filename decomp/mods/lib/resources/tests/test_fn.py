"""Native Fn admission and assignment through original ARM cursor code.

Explicit RAM fixture selects physical Fn (5), clears the cursor and installs
verified mod data words. No callee stubs, cursor patches or stock snapshot
changes. These isolated routine tests do not establish full UI/idle rendering.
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
SAVED=tuple(n for n in NAMES if n in ('r4','r5','r6','r7','r8','r9','r10','r11'))

class NativeFnTests(unittest.TestCase):
    fixture="fn-fixture"
    assignment_node_symbol="fn_fixture_assignment_node"
    owner_symbol="fn_fixture_setting"
    assignment_name=b'fn_fixture_range\0'
    fixture_init_max_instructions=1_000_000
    @classmethod
    def setUpClass(cls):
        cls.test_out=LIB/'out/tests'/cls.fixture.replace('-fixture','')
        cls.build=modtest.runtime(str(LIB/'tests'/cls.fixture))
        cls.manifest=modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as f:
            cls.symbols={s.name:s['st_value'] for s in ELFFile(f).get_section_by_name('.symtab').iter_symbols()}
    def setUp(self):
        payloads=[]
        for region in self.manifest['regions']:
            raw=(self.build/region['file']).read_bytes()
            self.assertEqual(sha256(raw).hexdigest(),region['sha256'])
            payloads.append((int(region['address'],16),raw))
        self.h=FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0','section4','section5','overlay48'),payloads=payloads,
            ram_fixture=((0xc90900,bytes(0x136c)),(0xcbd798,b'\x05')),
            patches=shared_words.patches(self.manifest['words'], ('kernel0','section4','section5','overlay48')))
        self.h.attach(system_timers())
        self.receipts=[]
        self.before=self.hashes()
        self.call('fn_fixture_init',max_instructions=self.fixture_init_max_instructions)
        self.assertEqual(self.var('fn_fixture_status'),0)
        self.id=self.var('fn_fixture_id')
        self.assignment_id=self.var('fn_fixture_assignment_id')
        self.owner=self.symbols[self.owner_symbol]
        self.assertEqual(self.before,self.hashes())
    def hashes(self):
        return {hex(b):sha256(self.h.read(b,0x170c)).hexdigest() for b in IMAGES}
    def test_installed_fn_transport_root_points_to_the_linked_view(self):
        root=0xb56384+0xa6*4
        hook=next(w for w in self.manifest['words'] if int(w['address'],16)==root)
        self.assertEqual(int(hook['old'],16),0)
        self.assertEqual(int(hook['new'],16),self.symbols['x70_qfn_fn_view'])
        self.assertEqual(self.word(root),self.symbols['x70_qfn_fn_view'])
    def word(self,p):return int.from_bytes(self.h.read(p,4),'little')
    def var(self,n):return self.word(self.symbols[n])
    def tearDown(self):
        after=self.hashes()
        self.assertEqual(self.before,after)
    def call(self,name,*args,stock=False,stop=None,fn_query=False,max_instructions=1_000_000):
        if stop:self.h.stop_at(stop,label='Original native option request boundary')
        self.h.board.native.memory_watch_begin(RANGES,limit=100000)
        try:
            r=self.h.call(self.symbols.get(name,name),args,max_instructions=max_instructions,
                record_stores=True,coverage=True,registers={n:0x12345678 for n in SAVED})
            probe=self.h.board.native.memory_watch_state()
        finally:
            self.h.board.native.memory_watch_end()
            if stop:self.h.remove(stop)
        self.receipts.append(dict(result=r,access=probe,stock_controller_boundary=stock,
            stock_fn_assignment_current_query=fn_query))
        self.assertIsNone(r['failure'])
        self.assertIsNone(probe['violation'])
        if stop:
            self.assertFalse(r['returned']);self.assertEqual(r['stopped_at'],stop)
        else:
            self.assertTrue(r['returned'])
            for n in SAVED:self.assertEqual(r['registers'][n],0x12345678)
        self.assertFalse(set(r['executed'])&({0x949e54,0x8b64f8} if stock else FORBIDDEN))
        cpu=[a for a in probe['records'] if a['source'].startswith('cpu-')]
        if fn_query:
            # The notification foundation reads previous via current() at
            # first stage. An unassigned Fn current delegates the real stock
            # button-5 byte getter; this is its sole permitted ordinary read.
            for a in cpu:
                self.assertEqual((a['source'],a['pc'],a['physical'],a['size']),
                    ('cpu-read',0x8a5484,0xc9bf3a,1))
        elif not stock:self.assertFalse(cpu)
        return r['registers']['r0'] if stop else r['return_value']
    def prepare_fn(self):
        self.assertEqual(self.call(0x10745cc,stop=0x10704bc),0xa6)
        pcs=self.receipts[-1]['result']['executed']
        self.assertIn(0x10745ec,pcs);self.assertIn(0x10747c0,pcs)
    def open(self,menu):
        self.assertEqual(self.call(0xf5bb60,1,menu,0,0,stock=True),1)
        self.assertEqual(self.word(0xc90900+0x1368),1)
    def close(self,menu,kind):
        self.assertEqual(self.call(0xf5bb60,2,menu,kind,0,stock=True),1)
        self.assertEqual(self.word(0xc90900+0x1368),0)
    def test_native_operation_request_aliases_popup_at_its_fn_root(self):
        self.prepare_fn()
        source=bytearray(self.h.read(self.symbols['fn_fixture_popup'],36))
        struct.pack_into('<I',source,0,0xa6)
        struct.pack_into('<I',source,4,4)
        struct.pack_into('<I',source,20,0)
        struct.pack_into('<H',source,32,0xa6)
        self.assertEqual(self.h.read(self.symbols['x70_qfn_fn_view'],36),
            bytes(source))
        self.assertEqual(self.word(0xb56384+0xa6*4),self.symbols['x70_qfn_fn_view'])
        self.open(0xa6)
        self.assertEqual(self.word(0xc90900),self.symbols['x70_qfn_fn_view'])
        self.assertEqual(self.word(0xc90904),0xa6) # original menu_cursor_set_node render root
        self.assertEqual(self.call(0x8a126c,stock=True),0xa6) # original report-index getter
        self.assertEqual(self.call('ui_setting_current_value',self.id),1)
        self.close(0xa6,0x1c)
    def test_native_popup_stages_accepts_once_and_cancel_restores(self):
        for kind,commits in ((0x1c,0),(0x1e,0),(0x1f,1)):
            self.prepare_fn();self.open(0xa6)
            self.call('ui_apply_setting',self.id,0)
            self.assertEqual(self.var('fn_fixture_value'),1)
            self.assertEqual(self.call('ui_setting_current_value',self.id),0)
            self.close(0xa6,kind)
            self.assertEqual(self.var('fn_fixture_commits'),commits)
            self.assertEqual(self.call('ui_setting_current_value',self.id),0 if commits else 1)
            self.call('x70_mod_setting_input',2,0xa6,kind,self.id)
            self.assertEqual(self.var('fn_fixture_commits'),commits)
    def test_request_is_consumed_once_and_disabled_assignment_uses_stock(self):
        self.assertEqual(self.call('x70_qfn_fn_assignment_read',0x197,0),self.id)
        self.assertEqual(self.call('x70_qfn_fn_request',0x85,stop=0x10704bc),0xa6)
        self.assertEqual(self.call('x70_qfn_fn_request',0x85,stop=0x10704bc),0x85)
        self.call('fn_fixture_disable',1)
        disabled=self.call(0x10745cc,stock=True,stop=0x10704bc)
        self.call('fn_fixture_assignment_clear')
        stock=self.call(0x10745cc,stock=True,stop=0x10704bc)
        self.assertEqual(disabled,stock)
        self.assertNotEqual(stock,0xa6)
    def test_native_eligibility_lookup_uses_mod_choice_and_stock_common_policy(self):
        # Exact original third assignment read/conversion, ending before
        # the stock common-policy callee. Ordinary stored Fn bytes are read
        # by stock; the lookup result is the registered mod view key.
        self.assertEqual(self.call(0x1043114,stock=True,stop=0x1042640),47)
        self.assertIn(0x1043134,self.receipts[-1]['result']['executed'])
        self.assertIn(0x1043148,self.receipts[-1]['result']['executed'])
        self.assertEqual(self.call('x70_qfn_fn_kind',0x192,0,1,0),47)
        # This isolated RAM fixture is not a ready REC boot. Preserve the
        # same common-policy result as stock's always-eligible kind 0x2e.
        self.assertEqual(self.call(0x1042640,47,stock=True),
            self.call(0x1042640,0x2e,stock=True))
        self.call('fn_fixture_assignment_clear')
        self.assertEqual(self.call('x70_qfn_fn_kind',0x192,0,1,0),
            self.call(0x8a1638,0x192,0,1,0))
    def check_assignment_label(self, resource):
        self.assertEqual(resource,self.symbols['fn_fixture_label'])
    def test_assignment_prefix_and_all_button_rows_preserve_stock_data(self):
        node=self.symbols[self.assignment_node_symbol]
        children,records=struct.unpack_from('<2I',self.h.read(node,36),24)
        self.assertEqual(self.h.read(children,24*8),self.h.read(0xa82bd8,24*8))
        self.assertEqual(self.h.read(records,24*32),self.h.read(0xa93304,24*32))
        self.assertEqual(self.word(children+24*8),47)
        self.assertEqual(self.word(records+24*32),0)
        self.check_assignment_label(self.word(records+24*32+4))
        self.assertEqual(self.word(children+25*8),0x7ffffffe)
        buttons=self.word(0xa7d6e4+0x18)
        self.assertEqual(struct.unpack('<16I',self.h.read(buttons,64)),tuple(v for i in range(8) for v in (i,node)))
        self.assertEqual(self.word(0xb56384+0x2b*4),node)
        for setting in range(0x192,0x19a):self.assertEqual(self.word(0xb55580+setting*4),0xa6e8a4)
        self.assertEqual(sha256(self.h.read(0xa6e8a4,48*16)).hexdigest(),
            '0cecb379781a960d3ca3ccf4581b039477a817249b1403bbdd29dbed1834abd6')
    def test_native_assignment_cancel_and_accept_change_only_stable_ram_map(self):
        self.call('fn_fixture_assignment_clear')
        for kind,expected in ((0x1c,0),(0x1e,0),(0x1f,self.owner)):
            self.open(0x2b)
            self.call('ui_apply_setting',self.assignment_id,47,fn_query=True)
            self.assertEqual(self.call('x70_qfn_assigned',5),0)
            self.assertEqual(self.call('ui_setting_current_value',self.assignment_id,fn_query=True),47)
            self.close(0x2b,kind)
            self.assertEqual(self.call('x70_qfn_assigned',5),expected)
            self.call('x70_mod_setting_input',2,0x2b,kind,self.assignment_id)
            self.assertEqual(self.call('x70_qfn_assigned',5),expected)
        name=self.call('x70_qfn_assigned_name',5)
        self.assertEqual(self.h.read(name,len(self.assignment_name)),self.assignment_name)
        self.assertEqual(self.var('fn_fixture_commits'),0)
    def test_disabled_owner_cannot_be_assigned_or_applied(self):
        self.call('fn_fixture_assignment_clear')
        self.open(0x2b)
        self.call('ui_apply_setting',self.assignment_id,47,fn_query=True)
        # Explicit fixture helper changes only the owner's availability.
        self.call('fn_fixture_disable',1)
        self.assertEqual(self.call('ui_setting_availability',self.assignment_id,47),2)
        self.close(0x2b,0x1f)
        self.assertEqual(self.call('x70_qfn_assigned',5),0)
        self.assertEqual(self.call('x70_qfn_assign',5,self.owner),0xffffffff)
        self.assertEqual(self.var('fn_fixture_commits'),0)

if __name__=='__main__':unittest.main()
