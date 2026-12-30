"""Link-sized menu storage, aliases, dynamic growth and init contract checks."""
import json
from pathlib import Path
import unittest
from elftools.elf.elffile import ELFFile
ROOT=Path(__file__).resolve().parents[5]
from decomp.mods.lib.menu.tests import test_pages as base
from decomp.tools import mod as mod_api
LIB=Path(__file__).resolve().parents[1]

class MenuPoolTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build=base.modtest.runtime(str(LIB/'tests/declared-pool-fixture'))
        cls.manifest=base.modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as stream:
            elf=ELFFile(stream);syms=list(elf.get_section_by_name('.symtab').iter_symbols())
            cls.symbols={s.name:s['st_value'] for s in syms}
            cls.sizes={s.name:s['st_size'] for s in syms}
            cls.layout_flags=elf.get_section_by_name('.x70mod.menu_text_layout')['sh_flags']
    def setUp(self):
        base.PagesTests.setUp(self)
    call=base.PagesTests.call
    put=base.PagesTests.put
    get=base.PagesTests.get
    var=base.PagesTests.var
    resource_text=base.PagesTests.resource_text
    def init(self):
        for entry in self.manifest['inits']:
            if entry['stage']=='early':self.call(int(entry['address'],16))
        self.assertEqual(self.var('x70_menu_status'),0)
    def test_actual_two_48_and_three_16_lists_with_aliases_fit_the_linked_pool(self):
        self.init();self.call('pool_decl_set_count',48)
        ids=set()
        for name,capacity in [('pool_decl_dynamic_0',48),('pool_decl_dynamic_1',48),
                              ('pool_decl_static_0',16),('pool_decl_static_1',16),('pool_decl_static_2',16)]:
            item=self.symbols[name]
            self.assertEqual(self.call('x70_menu_choice_capacity',item),capacity)
            for index in range(capacity):
                rid=self.call('x70_menu_internal_text_resource',item,index,0,0)
                self.assertNotEqual(rid,0);self.assertNotIn(rid,ids);ids.add(rid)
            self.assertEqual(self.call('x70_menu_internal_text_resource',item,capacity,0,0),0)
        aliases = [f'pool_decl_alias_{index}' for index in range(16)]
        for name in aliases:
            item=self.symbols[name]
            rid=self.call('x70_menu_internal_text_resource',item,0xffffffff,0,0)
            self.assertNotEqual(rid,0);self.assertNotIn(rid,ids);ids.add(rid)
            self.assertEqual(self.call('x70_menu_internal_text_resource',item,0xffffffff,1,1),rid)
        menu_text = self.manifest['menu_text']
        fixture_symbols = {symbol['name'] for symbol in self.manifest['symbols']
                           if symbol['mod'] == 'resource-declared-pool-fixture'}
        fixture_declarations = [item for item in menu_text['items'] if item['name'] in fixture_symbols]
        for declaration in fixture_declarations:
            if declaration['name'] in aliases:continue
            rid=self.call('x70_menu_internal_text_resource',self.symbols[declaration['name']],0xffffffff,0,0)
            self.assertNotEqual(rid,0);self.assertNotIn(rid,ids);ids.add(rid)
        self.assertEqual(len(ids),167)
        self.assertEqual(sum(item['label_entries'] + item['choice_entries']
                             for item in fixture_declarations), 167)  # 144 choices + 23 labels
        entries = menu_text['entries']
        entry_size = menu_text['entry_size']
        self.assertEqual(self.symbols['__x70_menu_text_end']-self.symbols['__x70_menu_text_start'],entries*entry_size)
        self.assertEqual(self.sizes['text_pool'],20)
        self.assertEqual(self.get(self.symbols['text_pool']+4),entries)
        used = self.get(self.symbols['text_pool']+8)
        self.assertGreaterEqual(used, len(ids))
        self.assertLessEqual(used, entries)
        self.assertEqual(entry_size,8)
        self.assertEqual(menu_text['ram_bytes'],entries*entry_size+20+len(menu_text['items'])*4)
        self.assertFalse(self.layout_flags&2,'compiler metadata must not occupy guest RAM')
        self.assertNotIn('alias_text_pool',self.symbols)
        self.assertEqual(self.var('x70_menu_status'),0)
    def test_visible_ids_survive_dynamic_shrink_growth_and_metadata_changes(self):
        self.init();item=self.symbols['pool_decl_dynamic_0'];self.call('pool_decl_set_count',48)
        ids=[self.call('x70_menu_internal_text_resource',item,i,0,0) for i in range(48)]
        for generation,count in enumerate((0,48,2,48,1,48)):
            self.call('pool_decl_set_count',count)
            for i,rid in enumerate(ids):
                self.assertEqual(self.call('x70_menu_internal_text_resource',item,i,generation%2,generation),rid)
                self.assertEqual(self.resource_text(rid),b'CHOICE')
        self.assertEqual(self.var('x70_menu_status'),0)
    def test_count_exceeding_declared_maximum_is_an_init_error(self):
        self.call('pool_decl_set_count',49)
        for entry in self.manifest['inits']:
            if entry['stage']=='early':self.call(int(entry['address'],16))
        self.assertEqual(self.var('x70_menu_status')&32,0)
        self.assertEqual(self.var('x70_menu_status')&16,16)
        self.assertEqual(self.call('x70_menu_item_node',self.symbols['pool_decl_dynamic_0']),0)

if __name__=='__main__':unittest.main()
