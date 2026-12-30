"""Declared capacity and stable cached ids, executed as guest ARM."""
from hashlib import sha256
import json
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile
LIB=Path(__file__).resolve().parents[1]
ROOT=LIB.parents[3]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from fujimod.emulator.registers import GENERAL, NAMES

class PoolTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB / 'tests/pool-fixture')
        cls.manifest=modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols={s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
    def setUp(self):
        payloads=[]
        for r in self.manifest['regions']:
            data=(self.build/r['file']).read_bytes()
            self.assertEqual(sha256(data).hexdigest(),r['sha256'])
            payloads.append((int(r['address'],16),data))
        self.h=FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0','section4','section5','overlay48'),payloads=payloads,ram_fixture=())
        self.results=[]
    def call(self,name,*args):
        saved={n:0x13579abc for n,r in NAMES.items() if r in GENERAL[4:12]}
        result=self.h.call(self.symbols[name],args,registers=saved,record_stores=True,max_instructions=100000)
        self.results.append(result)
        self.assertTrue(result['returned'],result['failure']);self.assertIsNone(result['failure'])
        for n,v in saved.items():self.assertEqual(result['registers'][n],v)
        return result['return_value']
    def test_declared_catalogs_and_full_menu_ceiling(self):
        # Same overflow reproducer, then fill every capacity the menu allows.
        identities=set()
        remembered=None
        for item in range(28):
            owner=self.h.alloc(8,data=f'{item:02d}'.encode()+b'\0'*6)
            for index in range(-1,48 if item<2 else 16):
                rid=self.call('pool_fixture_get',owner,index&0xffffffff,0,0)
                self.assertNotEqual(rid,0);self.assertNotIn(rid,identities)
                identities.add(rid)
                if remembered is None:remembered=(owner,index&0xffffffff,rid)
        self.assertEqual(len(identities),540)
        self.assertEqual(self.call('pool_fixture_used'),540)
        owner,index,rid=remembered
        self.assertEqual(self.call('pool_fixture_get',owner,index,0,7),rid)
        self.assertEqual(self.call('pool_fixture_used'),540)
        # Exceeding the declaration fails explicitly, with no ID reassignment.
        extra=self.h.alloc(8)
        self.assertEqual(self.call('pool_fixture_get',extra,0,0,0),0)
        self.assertEqual(self.call('pool_fixture_used'),540)
        # An entry's fields refuse what they cannot hold, before any lookup.
        for bad in ((0x8000,0,0),(index,0x100,0),(index,0,128),(index,0,0xffffff7f)):
            self.assertEqual(self.call('pool_fixture_get',owner,*bad),0)
        self.assertEqual(self.call('pool_fixture_get',owner,index,0,0xffffff80),rid)
    def test_visible_rows_keep_ids_as_text_icons_and_indent_change(self):
        owner=self.h.alloc(16,data=b'FIRST\0'+b'\0'*10)
        ids=[self.call('pool_fixture_get',owner,i,0,0) for i in range(48)]
        view=self.h.alloc(40)
        for generation in range(12):
            self.h.write(owner,f'NAME {generation:02d}\0'.encode()+b'\0'*8)
            for i,rid in enumerate(ids):
                self.assertEqual(self.call('pool_fixture_get',owner,i,generation%2,generation),rid)
                record=self.call('x70_text_view',rid,view)
                self.assertEqual(record,view)
                self.assertEqual(int.from_bytes(self.h.read(record+12,4),'little'),0xff00042a if generation%2 else 0)
                self.assertEqual(int.from_bytes(self.h.read(record+16,2),'little'),generation)
                callback=int.from_bytes(self.h.read(record+8,4),'little')
                result=self.h.call(callback,(record,),record_stores=True)
                self.results.append(result)
                self.assertTrue(result['returned'],result['failure'])
                self.assertEqual(self.h.read(result['return_value'],8),f'NAME {generation:02d}\0'.encode())
                self.assertEqual(self.call('x70_text_pool_index',record),i)
        self.assertEqual(self.call('pool_fixture_used'),48)

if __name__=='__main__':unittest.main()
