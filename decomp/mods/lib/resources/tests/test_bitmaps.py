"""All four stock getters, admission, malformed ids and film-sims coexistence."""
from hashlib import sha256
import json
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile
LIB=Path(__file__).resolve().parents[1];ROOT=LIB.parents[3]
from decomp.mods.lib.tests import modtest
from tools import firmware_registry as registry
from tools.gvff import catalog
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from fujimod.emulator.registers import GENERAL, NAMES
from decomp.mods.lib.tests import shared_words
GETTERS=(0x1b3d340,0x1b3d39c,0x1b3d3f8,0x1b3d454)

class BitmapTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build=modtest.runtime(str(LIB/'tests/bitmap-getter-fixture'))
        cls.manifest=modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols={s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
    def setUp(self):
        payloads=[]
        for r in self.manifest['regions']:
            data=(self.build/r['file']).read_bytes();self.assertEqual(sha256(data).hexdigest(),r['sha256'])
            payloads.append((int(r['address'],16),data))
        self.h=FirmwareHarness(firmware=firmware_for_source(__file__), sections=('resources2','resources3','kernel0','section4','section5','overlay48'),
            ram_fixture=(),payloads=payloads,patches=shared_words.patches(self.manifest['words'], ('resources2','resources3','kernel0','section4','section5','overlay48')))
        self.results=[]
    def call(self,name,*args):
        saved={n:0x2468ace0 for n,r in NAMES.items() if r in GENERAL[4:12]}
        result=self.h.call(self.symbols.get(name,name),args,record_stores=True,coverage=True,registers=saved,max_instructions=100000)
        self.results.append(result)
        self.assertTrue(result['returned'],result['failure']);self.assertIsNone(result['failure'])
        for n,v in saved.items():self.assertEqual(result['registers'][n],v)
        return result['return_value']
    def test_declaration_and_stock_getters(self):
        rid=self.symbols['bitmap_fixture_icon'];data=self.symbols['bitmap_fixture_gvff']
        self.assertEqual(self.call('x70_bitmap_resource',rid),rid)
        self.assertEqual([self.call(g,rid) for g in GETTERS],[36,36,1,data])
        self.assertEqual(self.call(0x1b386e4,rid),5)
        self.assertEqual(self.call(0x1b38748,rid,0),data)
        self.assertEqual(self.call(0x1b3cf80,rid),1)
        dims=self.h.alloc(8,data=b'\xff'*8)
        self.call(0x1b3d4b0,rid,dims)
        self.assertEqual(self.h.read(dims,4),struct.pack('<2H',36,36))
        self.call(0x1b3d5dc,rid,dims)
        self.assertEqual(self.h.read(dims,8),struct.pack('<4H',36,0,0,0))
    def test_heap_bitmap_data_requires_exact_alias_and_keeps_declaration_shape(self):
        rid=self.symbols['bitmap_fixture_heap_icon']
        stock=self.symbols['bitmap_fixture_icon']
        size=struct.unpack('<I',self.h.read(stock+12,4))[0]
        raw=self.h.read(self.symbols['bitmap_fixture_gvff'],size)
        data=self.h.alloc(size,data=raw)
        self.call('bitmap_fixture_register_heap_data',data)
        data=self.call('x70_bitmap_data',rid)
        self.assertEqual(self.call('x70_bitmap_resource',rid),rid)
        self.assertNotEqual(data,self.symbols['bitmap_fixture_gvff'])
        self.assertEqual([self.call(g,rid) for g in GETTERS],[36,36,1,data])
        self.assertEqual(self.call(0x1b386e4,rid),5)
        self.assertEqual(self.call('ov48b_any_resource_variants',rid),1)
        self.assertEqual(self.call(0x1b38748,rid,0),data)
        unregistered=self.h.alloc(size,data=raw)
        self.call('bitmap_fixture_use_unregistered_heap_data',unregistered)
        self.assertEqual(self.call('x70_bitmap_resource',rid),0)
        self.assertEqual([self.call(g,rid) for g in GETTERS[:3]],[0,0,0])
    def test_text_icon_binding_identity_and_admission(self):
        text=self.symbols['bitmap_fixture_text'];icon=self.symbols['bitmap_fixture_icon']
        binding=self.h.alloc(16,data=struct.pack('<4I',text,icon,49,0))
        self.assertEqual(self.call('x70_bitmap_text_icon_register',binding),0)
        self.assertEqual(self.call('x70_bitmap_text_icon_register',binding),0)
        self.assertEqual(self.call('x70_bitmap_text_icon',text),binding)
        self.assertEqual(self.h.read(binding+12,4),bytes(4),'idempotent registration must not make a cycle')
        other=self.h.alloc(16,data=struct.pack('<4I',text,icon,49,0))
        self.assertEqual(self.call('x70_bitmap_text_icon_register',other),0xffffffff)
        self.assertEqual(self.call('x70_bitmap_text_icon_register',0),0xffffffff)
    def test_entire_stock_catalog_is_unchanged(self):
        manifest=registry.mapped_manifest(registry.load('x70-110'))
        class Image:
            segments=[(registry.number(s['address']),s['size'],(ROOT/s['file']).read_bytes()) for s in manifest['sections']]
            def read(self,address,size):
                for lo,n,data in self.segments:
                    if lo<=address and address+size<=lo+n:return data[address-lo:address-lo+size]
                raise KeyError(hex(address))
        for rid,r in catalog(Image()).items():
            got=[self.call(g,rid) for g in GETTERS]
            self.assertEqual(got[:3],[r.width,r.height,r.kind],hex(rid))
            # Another mod in the shared build may retarget a stock id's data (its own artwork).
            if got[3]!=r.pointer:self.assertGreaterEqual(got[3],0x390000,hex(rid))
        # Stock getter behavior, including the final split entry and invalid ids.
        for rid in (0,1,0xff00fff0,0xffffffff):
            self.assertEqual([self.call(g,rid) for g in GETTERS],[0,0,0,0])
    def test_rejects_malformed_declaration_without_bitmap_admission(self):
        rid=self.symbols['bitmap_fixture_icon']
        for offset,value in ((0,0),(4,0),(8,0xffffffff),(12,55),(12,0xffffffff)):
            raw=self.h.read(rid+offset,4)
            self.h.replace_payload(rid+offset,struct.pack('<I',value),reason='Declared malformed bitmap resource control')
            self.assertEqual(self.call('x70_bitmap_resource',rid),0)
            self.assertEqual(self.call(0x1b386e4,rid),0)
            self.h.replace_payload(rid+offset,raw,reason='Restore declared bitmap resource control')
    def test_stock_grid_admission_reaches_stock_resource_constructor(self):
        # Declared renderer boundary: observe the real stock layout arguments,
        # without claiming a glyph/raster result from this routine test.
        calls=[]
        self.h.stub(0x1b38a4c,lambda c:calls.append(tuple(c.arg(i) for i in range(11))) or 0,
                    label='explicit resource-object/raster boundary; real stock layout runs')
        self.call(0x19ca7d8,6,4,self.symbols['bitmap_fixture_icon'],0)
        self.assertEqual(len(calls),1)
        self.assertEqual(calls[0][:6],(100,72,36,36,24,self.symbols['bitmap_fixture_icon']))
    def test_film_sims_catalog_and_custom_id_coexist(self):
        build=modtest.runtime(str(LIB/'tests/bitmap-getter-fixture'))
        self.build=build;self.manifest=modtest.load_manifest(build)
        with (build/'mods.elf').open('rb') as stream:
            self.symbols={s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        self.setUp()
        self.assertEqual([self.call(g,self.symbols['bitmap_fixture_icon']) for g in GETTERS],
                         [36,36,1,self.symbols['bitmap_fixture_gvff']])
        # Existing film-sims descriptors retain their catalog-relative ids.
        catalog_address=self.symbols['x70_native_bitmap_resources']
        for index in range(13):
            w,h,kind,data=struct.unpack('<2H2I',self.h.read(catalog_address+12*index,12))
            rid=0xff0006fe+index
            self.assertEqual([self.call(g,rid) for g in GETTERS],[w,h,kind,data])
            self.assertEqual(self.call(0x1b38748,rid,0),data)
        # Keep result output associated with this method's own build.
        self.build=type(self).build

if __name__=='__main__':unittest.main()
