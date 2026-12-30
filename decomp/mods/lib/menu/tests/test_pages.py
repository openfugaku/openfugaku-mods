"""Stock cursor navigation with verified card payload/hooks (no camera).

Packet-read and asynchronous poster are declared boundaries. Real stock
setting policy, cursor, report and tree routines
execute in FirmwareHarness. ADC/raster integration is page_probe.py.
"""
import json
from hashlib import sha256
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests import shared_words
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from fujimod.emulator.registers import GENERAL, NAMES
CALLEE_SAVED = tuple(name for name, register in NAMES.items() if register in GENERAL[4:12])

class PagesTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB/'tests/page-probe-scroll')
        cls.manifest = json.loads((cls.build/'manifest.json').read_text())
        with (cls.build/'mods.elf').open('rb') as stream:
            elf = ELFFile(stream)
            symbols = list(elf.get_section_by_name('.symtab').iter_symbols())
            cls.symbols = {s.name: s['st_value'] for s in symbols}
            cls.symbol_sizes = {s.name: s['st_size'] for s in symbols}
            source = None
            root_tables = []
            for symbol in symbols:
                if symbol['st_info']['type'] == 'STT_FILE':
                    source = symbol.name
                elif source == 'page_roots.c' and symbol.name == 'roots':
                    root_tables.append(symbol)
            roots, = root_tables
            stream.seek(next(elf.address_offsets(roots['st_value'])))
            cls.compiled_page_roots = tuple(stream.read(roots['st_size']))

    def setUp(self):
        payloads = []
        for region in self.manifest['regions']:
            data = (self.build/region['file']).read_bytes()
            self.assertEqual(sha256(data).hexdigest(), region['sha256'])
            payloads.append((int(region['address'], 16), data))
        self.h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0','section4','section5','overlay48','overlay4b'),
            ram_fixture=((0xc90900, bytes(0x136c)),), payloads=payloads,
            patches=shared_words.patches(self.manifest['words'], ('kernel0','section4','section5','overlay48','overlay4b')))
        # Native callback logging reads the kernel timer for its timestamp.
        from tools.emulator.prepare.core_devices import kernel_timers
        self.h.attach(kernel_timers())
        self.results = []
        self.posts = []
        self.h.stub(0x103c528, 0, label='declared packet-read boundary; explicit raw packet')
        self.h.stub(0x10dfea4, 0, label='declared asynchronous redraw queue')
        self.h.stub(0x19cf6f4, 0, label='declared resource visibility/stock overlay task boundary')
        self.h.stub(0x10dfbf0, 0, label='declared stock overlay parameter-bank snapshot boundary')
        self.h.stub(0x10dff5c, lambda c: self.posts.append(c.arg(0)) or 0,
            label='declared asynchronous buffered event queue')
        self.commands = []
        def command(ctx):
            value = ctx.arg(0)
            self.commands.append(value)
            self.posts.append({0x137:0x4116,0x136:0x4115,0x410:0x4188,
                               0x400:0x40e3,0x509:0x41e9}.get(value,value))
            return 0
        self.h.stub(0x106b530, command,
            label='declared deferred UI command queue; mapped screen labels retained for assertions')
        self.put(0xcbd3e0, 3)
        self.initialized = False
        self.call('menu_input_boot')

    def call(self, name, *args):
        # Conformance fixtures can also call the linked boot initializers by address.
        is_early_init = isinstance(name, int) and any(
            name == int(entry['address'], 16) for entry in self.manifest['inits']
            if entry['stage'] == 'early')
        is_boot = is_early_init or name in ('menu_input_boot', 'x70_menu_shooting_init')
        limit = 20_000_000 if is_boot else 1_000_000
        result = self.h.call(self.symbols.get(name, name), args, max_instructions=limit,
            record_stores=True, coverage=True, registers={name:0x12345678 for name in CALLEE_SAVED})
        self.results.append(result)
        self.assertTrue(result['returned'], result.get('failure'))
        self.assertIsNone(result['failure'])
        for name in CALLEE_SAVED: self.assertEqual(result['registers'][name], 0x12345678)
        return result['return_value']

    def put(self, address, value): self.h.write(address, struct.pack('<I',value))
    def get(self, address): return int.from_bytes(self.h.read(address,4),'little')
    def var(self, name): return self.get(self.symbols[name])
    def init(self):
        self.call('x70_menu_shooting_init'); self.initialized = True
        self.assertEqual(self.var('x70_menu_status'), 0)
    def node(self, item): return self.call('x70_menu_item_node', self.symbols[item])
    def resource_text(self, resource):
        # A declaration reads in place; a pooled id is built into the view.
        record = self.call('x70_text_view', resource, self.h.alloc(40))
        self.assertNotEqual(record, 0)
        self.assertEqual(self.get(record), 0x58545852)
        self.assertEqual(self.get(record+4), 0)  # callback-backed declaration
        callback = self.get(record+8)
        self.assertNotEqual(callback, 0)
        text = self.call(callback, record)
        self.assertNotEqual(text, 0)
        return self.h.read(text,64).split(b'\0')[0]
    def event(self, event): return self.call(0xf5bb60, event, self.get(self.get(0xc90900)), 1 if event in (4,5) else 0x17, 0)
    def key(self, key, phase=0):
        packet = self.h.alloc(16, data=struct.pack('<2I2HI',key,0,phase,0,0))
        result = self.call('x70_menu_read_event', packet)
        return result, self.get(packet)
    def open(self):
        if not self.initialized: self.init()
        row = next(row for row in range(64)
                   if self.call('x70_menu_row_item',0xa9cc2c,row) == self.symbols['probe_page'])
        self.put(0xc90900, 0xa9cc2c); self.put(0xc90908,row); self.put(0xc9090c,row)
        self.put(0xc90910,row+1); self.put(0xc90918,row+1); self.put(0xc9091c,row+1)
        self.put(0xc91c60,1); self.put(0xc91c68,1)
        self.event(0x10)
        self.assertEqual(self.get(0xc90900), self.node('probe_page'))

    def test_tree_sorted_slots_actions_and_idempotence(self):
        self.init()
        page = self.node('probe_page')
        self.assertEqual(self.get(0xb56384+0xa1*4),0)
        self.open()
        self.assertEqual(self.get(page),0xa1)
        self.assertEqual(self.get(0xb56384+0xa1*4),page)
        children = self.get(page+0x18)
        self.assertEqual([self.get(children+i*8) for i in range(8)], list(range(1,9)))
        self.assertEqual(self.get(children+8*8),0x7ffffffe)
        self.assertEqual(self.get(children+4),self.node('probe_action'))
        self.assertEqual(self.get(children+12),self.node('probe_choice'))
        self.assertEqual(self.get(children+20),self.node('probe_nested'))
        count = self.var('x70_menu_item_count'); self.call('x70_menu_shooting_init')
        self.assertEqual(self.var('x70_menu_item_count'),count)

    def test_row_storage_is_exact_and_separate_from_value_tables(self):
        self.init()
        storage = self.manifest['menu_rows']
        start = self.symbols['__x70_menu_rows_start']
        end = self.symbols['__x70_menu_rows_end']
        self.assertTrue(start & 0x40000000, 'UI/UILIB row tables must be uncached')
        fixture_symbols = {symbol['name'] for symbol in self.manifest['symbols']
                           if symbol['mod'] == 'menu-page-scroll-probe'}
        tables = [row for row in storage['items'] if row['name'] in fixture_symbols]
        self.assertEqual(sum(row['bytes'] for row in tables), 412)
        self.assertEqual(sum(row['count'] for row in tables if row['page']), 9)
        self.assertEqual(storage['bytes'], end - start)
        for table in tables:
            node = self.node(table['name'])
            children, records = self.get(node + 24), self.get(node + 28)
            if table['page']:
                self.assertEqual(children, start + table['offset'])
                self.assertEqual(records, children + 8 * (table['count'] + 1))
                self.assertEqual(self.get(children + 8 * table['count']), 0x7ffffffe)
            else:
                self.assertEqual(table['bytes'], 0)
                self.assertFalse(start <= children < end)
                self.assertFalse(start <= records < end)

    def test_occupied_slot_preserved(self):
        self.h.data_override(0xb56384+0xa1*4, struct.pack('<I',0xa9cc2c),
            reason='Declared preexisting owner of otherwise vacant mod page slot')
        self.init()
        self.assertEqual(self.get(0xb56384+0xa1*4),0xa9cc2c)
        self.open()
        self.assertEqual(self.get(self.node('probe_page')),0xa2)
        self.event(4); self.event(4); self.event(0x10)
        self.assertEqual(self.get(self.node('probe_nested')),0xa5)

    def test_exhausted_slot_pool_refuses_page(self):
        # The planned active path can use fewer roots than the compiled fallback pool.
        slots = self.compiled_page_roots
        for slot in slots:
            self.h.data_override(0xb56384+slot*4, struct.pack('<I',0xa9cc2c),
                reason='Declared preexisting owner of a mod card slot')
        self.init()
        self.assertGreater(self.var('x70_menu_item_count'),0)
        self.assertEqual(self.call('x70_menu_internal_prepare_open', self.symbols['probe_page']),0)
        self.assertEqual(self.var('x70_menu_status'),16)
        for slot in slots:
            self.assertEqual(self.get(0xb56384+slot*4),0xa9cc2c)

    def test_depth_guard_preserves_stock_history(self):
        parent = 0
        for _ in range(8):
            node = self.h.alloc(0x24, data=bytes(0x24))
            self.put(node+0x14,parent); parent = node
        self.h.data_override(0xa9cc2c+0x14, struct.pack('<I',parent),
            reason='Declared nine-level parent chain at stock cursor-history limit')
        self.call('x70_menu_shooting_init')
        self.assertEqual(self.var('x70_menu_status'),16)
        self.assertEqual(self.var('x70_menu_item_count'),0)
        self.assertEqual(self.get(0xb56384+0xa1*4),0)

    def test_stock_up_down_paging_and_parent_position(self):
        self.open()
        self.assertEqual(self.get(0xc90908),0)
        self.key(2); self.assertEqual(self.get(0xc90908),7)
        report = self.h.alloc(44)
        self.call(0x8a0dbc, report)
        self.assertEqual(self.get(report),1)
        self.assertEqual(self.get(report+0x24),2)  # stock six-slot page 2
        self.key(3); self.assertEqual(self.get(0xc90908),0)
        for _ in range(6): self.event(4)
        self.assertEqual(self.get(0xc90908),6)
        self.event(0x11)
        self.assertEqual(self.get(0xc90900),0xa9cc2c)
        self.assertEqual(self.get(0xc90908),next(row for row in range(64)
            if self.call('x70_menu_row_item',0xa9cc2c,row) == self.symbols['probe_page']))
        self.assertEqual(self.posts[-1],0x40e3)

    def test_action_repeat_release_and_dynamic_value(self):
        self.open()
        self.assertEqual(self.key(1)[0],1)
        self.assertEqual(self.var('probe_actions'),1)
        self.key(1,0x40); self.key(1,0x80)
        self.assertEqual(self.var('probe_actions'),1)
        self.assertEqual(self.get(0xc90900),self.node('probe_page'))
        address = self.call('action_value',self.symbols['probe_action'])
        self.assertEqual(self.h.read(address,5),b'DONE\0')

    def test_choice_stock_current_marker_apply_and_unmodified_close_key(self):
        self.open(); self.event(4); self.event(0x10)
        self.assertEqual(self.get(0xc90900),self.node('probe_choice'))
        self.assertEqual(self.get(0xc90908),2) # hidden blank, logical current 1
        self.assertEqual(self.get(0xc918c0),2)
        self.event(5); self.assertEqual(self.get(0xc90908),1)
        self.assertEqual(self.key(1),(0,1))
        self.assertEqual(self.key(1,0x40),(0,1)); self.assertEqual(self.key(1,0x80),(0,1))
        self.assertEqual(self.var('probe_value'),1)
        id=self.get(self.node('probe_choice')+8)
        self.call(0x1082800,id,0)
        self.assertEqual(self.var('probe_value'),1)
        self.call(0x1086a88,0x11,self.get(self.node('probe_choice')),0x1f,id)
        self.assertEqual(self.var('probe_value'),0)
        self.event(0x11)
        self.assertEqual(self.get(0xc90900),self.node('probe_page'))
        self.assertEqual(self.get(0xc90908),1)

    def test_nested_page_and_top_slot_summary(self):
        self.open(); self.event(4); self.event(4); self.event(0x10)
        nested = self.node('probe_nested')
        self.assertEqual(self.get(0xc90900),nested)
        summary = self.h.alloc(24)
        self.call('x70_menu_card_summary',self.get(nested),summary)
        self.assertEqual(self.get(summary+8),1) # renderer does not center its one row
        self.assertEqual(self.get(nested+12),6) # UI still uses six-row paging
        self.event(0x10); self.assertEqual(self.var('probe_actions'),1)
        self.event(0x11)
        self.assertEqual(self.get(0xc90900),self.node('probe_page'))
        self.assertEqual(self.get(0xc90908),2)
        self.assertEqual(self.posts[-1],0x4188)

    def test_page_labels_and_popup_names_are_stock_resources(self):
        self.open()
        page = self.node('probe_page')
        records = self.get(page+0x1c)
        label = self.get(records)
        self.assertEqual(self.get(records+4), label)
        self.assertEqual(self.resource_text(label), b'ACTION')
        # X70_TEXT_ROW_CARD uses stock 0x522's card-row fitting budget;
        # X70_TEXT_ROW_LIST (1) uses the distinct stock list-row budget.
        self.assertEqual(self.h.read(label+18,2), b'\x02\0')
        self.event(4); self.event(0x10)
        choice = self.node('probe_choice')
        popup_records = self.get(choice+0x1c)
        self.assertEqual(self.get(popup_records), 0)  # card value remains separate
        names = [self.get(popup_records+i*32+4) for i in range(1,3)]
        self.assertEqual([self.resource_text(r) for r in names], [b'OFF', b'ON'])
        self.assertTrue(all(self.h.read(r+18,2)==b'\0\0' for r in names))
        # A popup retains its parent's label resource. Stock owns the pane,
        # palette and clipping; the raster suite checks those pixels.
        self.assertEqual(self.get(records), label)
        self.assertEqual(self.resource_text(label), b'ACTION')

    def test_card_value_boundary_preserves_native_popup_name_lookup(self):
        self.open()
        self.assertNotEqual(self.symbols.get('x70_menu_item_value_resource', 0), 0)
        page = self.node('probe_page')
        node = self.node('probe_choice')
        args = (self.get(page), self.get(node + 8), 1, 1)
        expected = self.call(0xf5a9f0, *args)
        self.assertEqual(self.call('x70_menu_cards_value_resource', *args), expected)


class PopupWindowTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB/'tests/page-probe-choices')
        cls.manifest = json.loads((cls.build/'manifest.json').read_text())
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols = {s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
    setUp=PagesTests.setUp
    tearDown=PagesTests.tearDown
    call=PagesTests.call
    put=PagesTests.put
    get=PagesTests.get
    var=PagesTests.var
    init=PagesTests.init
    node=PagesTests.node
    resource_text=PagesTests.resource_text
    event=PagesTests.event
    key=PagesTests.key
    open=PagesTests.open

    def test_eighth_current_choice_and_stock_window(self):
        self.open(); self.event(4); self.event(0x10)
        self.assertEqual(self.get(0xc90908),8)
        self.assertEqual(self.get(0xc90914),2)
        self.assertEqual(self.get(0xc918cc),2)
        self.assertEqual(self.get(self.node('probe_choice')+12),6)
        records=self.get(self.node('probe_choice')+0x1c)
        resources=[self.get(records+(i+1)*32+4) for i in range(8)]
        self.assertEqual([self.resource_text(r) for r in resources],
                         [b'OFF',b'ON',b'LEVEL 3',b'LEVEL 4',b'LEVEL 5',b'LEVEL 6',b'LEVEL 7',b'LEVEL 8'])
        self.assertEqual(len(set(resources)),8)
        first=self.get(0xc90914)
        self.assertEqual([self.resource_text(r) for r in resources[first:first+6]],
                         [b'LEVEL 3',b'LEVEL 4',b'LEVEL 5',b'LEVEL 6',b'LEVEL 7',b'LEVEL 8'])
        self.event(5);self.assertEqual(self.get(0xc90908),7);self.assertEqual(self.get(0xc90914),2)
        self.event(4);self.event(4);self.assertEqual(self.get(0xc90908),1);self.assertEqual(self.get(0xc90914),0)
        self.assertEqual(self.key(1),(0,1))
        id=self.get(self.node('probe_choice')+8)
        self.call(0x1082800,id,0)
        self.call(0x1086a88,0x11,self.get(self.node('probe_choice')),0x1f,id)
        self.assertEqual(self.var('probe_value'),0)

if __name__ == '__main__': unittest.main()
