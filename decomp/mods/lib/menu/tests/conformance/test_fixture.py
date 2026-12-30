"""Real stock tree/cursor checks for the conformance fixture (DriverHarness).

The asynchronous/UI/font boundaries are the explicit ones from test_pages;
this does not claim raster, ADC, flash, or whole-board conformance.
"""
import json
from pathlib import Path
import unittest
from elftools.elf.elffile import ELFFile
ROOT=Path(__file__).resolve().parents[6]
from decomp.mods.lib.menu.tests import test_pages as base


class FixtureTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build=base.modtest.runtime(Path(__file__).with_name('fixture'))
        cls.manifest=json.loads((cls.build/'manifest.json').read_text())
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols={s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
    setUp=base.PagesTests.setUp
    call=base.PagesTests.call
    put=base.PagesTests.put
    get=base.PagesTests.get
    var=base.PagesTests.var
    node=base.PagesTests.node
    event=base.PagesTests.event
    key=base.PagesTests.key
    resource_text=base.PagesTests.resource_text

    def tearDown(self):
        out=base.LIB/'out/conformance/fixture-unit/results';out.mkdir(parents=True,exist_ok=True)
        (out/(self._testMethodName+'.json')).write_text(json.dumps(self.results,indent=2)+'\n')

    def init(self):
        for entry in self.manifest['inits']:
            if entry['stage']=='early':self.call(int(entry['address'],16))
        self.initialized=True
        self.assertEqual(self.var('x70_menu_status'),0)

    def open(self,empty=False):
        self.init()
        self.put(0xc90900,0xa8e65c);self.put(0xc90908,6 if empty else 0)
        self.put(0xc9090c,6 if empty else 0)
        for address in (0xc90910,0xc90918,0xc9091c):self.put(address,2)
        self.put(0xc91c60,1);self.put(0xc91c68,1)
        self.key(5)
        self.assertEqual(self.get(0xc90900),self.node('cf_card'))
        self.assertEqual(self.get(0xc90908),0)

    def test_first_slot_resources_and_empty_context(self):
        self.open(empty=True)
        self.assertEqual(self.get(0xc9091c),2)
        records=self.get(self.node('cf_card')+28)
        self.assertEqual(self.resource_text(self.get(records)),b'SAVE CURRENT SETTINGS')
        self.assertEqual(self.resource_text(self.get(records+32)),b'ISO')
        self.assertEqual(self.call('x70_menu_page_context'),7)

    def test_dynamic_catalog_current_48_entries_and_wrap(self):
        self.open()
        self.event(4);self.event(4);self.key(5)
        self.assertEqual(self.get(0xc90900),self.node('cf_dynamic_0'))
        self.assertEqual(self.get(0xc9091c),48)
        self.assertEqual(self.get(0xc90908),48)
        records=self.get(self.node('cf_dynamic_0')+28)
        self.assertEqual(self.resource_text(self.get(records+48*32+4)),b'RECIPE 48')
        self.event(4);self.assertEqual(self.get(0xc90908),1)
        self.assertEqual(self.resource_text(self.get(records+32+4)),b'RECIPE 01')

    def test_other_dynamic_lists_do_not_exhaust_text_pool(self):
        self.build=base.modtest.runtime(Path(__file__).with_name('fixture-pool'))
        self.manifest=json.loads((self.build/'manifest.json').read_text())
        with (self.build/'mods.elf').open('rb') as stream:
            self.symbols={s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        self.setUp()
        for entry in self.manifest['inits']:
            if entry['stage']=='early':self.call(int(entry['address'],16))
        self.assertEqual(self.var('x70_menu_status')&32,0,'text-pool status bit 32 with two 48-entry and three 16-entry lists')
        self.open()
        for row,count in ((2,48),(3,48),(4,16),(5,16),(10,16)):
            while self.get(0xc90908)!=row:self.event(4)
            self.key(5)
            # Node construction names all choices; then walk each index to
            # guard future implementations which create resources lazily.
            for _ in range(count):
                self.event(4)
                self.assertEqual(self.var('x70_menu_status')&32,0,
                                 'text-pool status bit 32 on catalog row '+str(row))
            self.event(0x11)


if __name__=='__main__':unittest.main()
