"""Custom settings v3 storage on the real stock filesystem/SD handlers.

The catalog lists FUJIMOD/CSETTING then FUJIMOD/RECIPES, new files go to
CSETTING, and the decoded cache is only CURRENT, C1..C7 and one working
entry. These cases exercise the catalog, the cache and the card operations;
places and library views live in test_marks.py.
"""
import json
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile

ROOT=Path(__file__).resolve().parents[4]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.emulator.fixtures.x70_110_storage import X70StorageFixture


class RecipeStorageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('recipes')
        cls.manifest=modtest.load_manifest(cls.build)
        cls.symbols={v['name']:int(v['address'],16) for v in cls.manifest['symbols']}
        cls.symbols.update(modtest.mod.build.read_symbols('app'))
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()
                                if s.entry.st_info.bind=='STB_GLOBAL'})

    def fixture(self,source=None,*,readonly=(),extra=None,drain=True):
        source=source or b'{"name":"A","film_simulation":"Velvia","iso":800}'
        # These cases use SD cards that have already completed stock-slot import.
        files={'FUJIMOD/CSETTING/A.JSN':source,
               'FUJIMOD/SETTINGS.JSN':b'{"recipes":{"stock_imported":true,"c1":"A.JSN","current":"A.JSN","active":1}}',
               **(extra or {})}
        def install(f):f.storage=X70StorageFixture(f.h,files,read_only=readonly)
        # COLOR CHROME's still passes hook overlays 4a and 4b.
        self.f=NativeFixture(self.build,max_instructions=6_000_000,extra_sections=('overlay4a','overlay4b'),
            extra_ram_fixture=((0xcc74c0,struct.pack('<2I',0x60880,0xf0860)),),native_setup=install)
        self.s=self.f.storage
        self.protocol_boundaries={0x944568,0x94424c}
        for address in self.protocol_boundaries:
            self.f.h.stub(address,0,label='Unbooted external strobe protocol endpoint')
        self.protocol_boundaries=set(self.f.h._breakpoints)
        self.f.put(self.symbols['ui_input_settings'],0x21)
        self.f.put(0xcb05d8+0xce08,3)
        self.f.h.write(self.symbols['ui_current_operation_status']+140,struct.pack('<H',4))
        self.f.put(0xc64ef0+128,1)
        # Recipes mirror C1–C7 through the bank provider bound at overlay startup.
        bank_init = next(init for init in self.manifest['inits']
                         if (init['mod'], init['name']) == ('lib-resources/settings', 'bind_bank_choices'))
        self.s.call(int(bank_init['address'], 16), ())
        self.call('recipes_boot')
        if drain:self.assertEqual(self.drain(),0)

    def call(self,name,*args):
        value=self.s.call(self.symbols[name],args)
        return value if value<0x80000000 else value-0x100000000
    def text(self,value):return self.f.h.alloc(len(value)+1,data=value.encode()+b'\0')
    def status(self):
        return struct.unpack('<10i',self.f.h.read(self.symbols['recipes_status'],40))
    def drain(self):
        for _ in range(700):
            self.call('x70_settings_tick',self.symbols['recipes_settings']);self.s.pump()
            self.call('x70_settings_tick',self.symbols['recipes_marks_settings']);self.s.pump()
            self.call('recipes_tick');self.s.pump()
            if not self.status()[0]:break
        else:self.fail('Recipe operation did not complete')
        self.assertEqual(set(self.f.h._breakpoints),self.protocol_boundaries,
                         'All stock filesystem/profile/SD handlers must execute')
        return self.status()[2]
    def mapping(self):return json.loads(self.s.read_file('C:/FUJIMOD/SETTINGS.JSN')).get('recipes',{})
    def marks(self):return json.loads(self.s.read_file('C:/FUJIMOD/SETTINGS.JSN')).get('recipe_marks',{})
    def document(self,path='CSETTING/A.JSN'):return json.loads(self.s.read_file('C:/FUJIMOD/'+path))
    def catalog(self):
        result=[]
        for i in range(self.call('recipes_catalog_count')):
            p=self.call('recipes_catalog_file',i)
            if not p:continue
            raw=self.f.h.read(p,84)
            author=self.call('recipes_author_name',raw[82])
            result.append(dict(file=raw[:13].split(b'\0')[0].decode(),
                name=raw[13:77].split(b'\0')[0].decode(),
                film=int.from_bytes(raw[78:80],'little',signed=True),
                folder=raw[80],protected=raw[81],original=raw[83],
                author=bytes(self.f.h.read(author,64)).split(b'\0')[0].decode()))
        return result
    def index(self,file):
        for i,entry in enumerate(self.catalog()):
            if entry['file'].lower()==file.lower():return i
        raise AssertionError(file)
    def place(self,index):return self.call('recipes_place',index)
    def slot(self,index):return self.call('recipes_slot',index)
    def slot_file(self,slot):return self.call('recipes_slot_file',slot)
    def restart(self):
        from elftools.elf.elffile import ELFFile
        with (self.build/'mods.elf').open('rb') as stream:
            elf=ELFFile(stream);queue=elf.get_section_by_name('.symtab').get_symbol_by_name('FM_cardioQueue')[0]
            address,size=queue['st_value'],queue['st_size'];section=elf.get_section(queue['st_shndx'])
            linked=section.data()[address-section['sh_addr']:][:size]
        assert len(linked)==size
        def power_on(context):context.write(address,linked)
        self.f.h.observe(self.symbols['recipes_boot'],power_on,label='Power-on: lib/cardio RAM starts over')
        self.call('recipes_boot');self.f.h.remove(self.symbols['recipes_boot'])
        self.assertEqual(self.drain(),0)
    def remove(self):
        self.s.set_available(False)
        # The isolated mount has no key task to deliver the debounced removal.
        # Without it, storage was closed for a sleep.
        self.call('FM_CardioQueue_removed');self.call('recipes_tick')
        for _ in range(20):
            self.call('x70_settings_tick',self.symbols['recipes_settings']);self.s.pump()
    def insert(self):
        self.s.set_available(True);self.call('recipes_tick');self.assertEqual(self.drain(),0)


    def test_create_writes_to_csetting_and_pins_a_favorite(self):
        self.fixture();self.s.operations.clear()
        self.assertEqual(self.call('recipes_create',self.text('New'),0,3),0)
        self.assertEqual(self.call('recipes_create',self.text('Busy'),0,0),-1)
        self.assertEqual(self.drain(),0)
        catalog=self.catalog();entry=next(e for e in catalog if e['name']=='New')
        self.assertEqual((entry['file'],entry['folder']),('NEW000.JSN',0))
        self.assertIn('FUJIMOD/CSETTING/NEW000.JSN',self.s.files())
        mapping=self.mapping();self.assertEqual(mapping['c3'],'NEW000.JSN')
        self.assertEqual(mapping['current'],'NEW000.JSN')
        index=self.index('NEW000.JSN')
        self.assertEqual((self.place(index),self.slot(index),self.slot_file(3)),(1,3,index))
        self.assertEqual(self.status()[4],3)
        self.assertNotIn('FUJIMOD/RECIPES/SAVING.TMP',self.s.files())

    def test_create_in_library_becomes_current(self):
        self.fixture()
        self.assertEqual(self.call('recipes_create',self.text('Library'),0,0),0)
        self.assertEqual(self.drain(),0)
        index=self.index('LIBRA000.JSN')
        self.assertEqual(self.place(index),0)
        self.assertEqual(self.mapping()['current'],'LIBRA000.JSN')
        self.assertEqual(self.status()[9],index)

    def test_create_with_a_source_does_not_change_current(self):
        self.fixture()
        live=self.f.h.alloc(4096)
        self.assertEqual(self.call('recipes_capture',live,self.text('Source'),0)>=0,True)
        before=self.mapping().get('current')
        self.assertEqual(self.call('recipes_create',self.text('Copy'),live,0),0)
        self.assertEqual(self.drain(),0)
        self.assertEqual(self.mapping().get('current'),before)
        self.assertEqual(self.document('CSETTING/COPY000.JSN')['name'],'Copy')

    def test_protected_refuses_write_rename_and_erase(self):
        self.fixture(b'{"name":"A","film_simulation":"Velvia","protected":true}')
        recipe=self.call('recipes_recipe',0)
        self.assertTrue(recipe)
        self.assertEqual(self.call('recipes_write',0,recipe),-13)
        self.assertEqual(self.call('recipes_rename',0,self.text('No')),-13)
        self.assertEqual(self.call('recipes_erase',0),-13)
        self.assertEqual(self.call('recipes_set_protected',0,0),0);self.assertEqual(self.drain(),0)
        self.assertFalse(self.catalog()[0]['protected'])
        self.assertEqual(self.call('recipes_write',0,recipe),0);self.assertEqual(self.drain(),0)

    def test_write_updates_values_and_keeps_authored_metadata(self):
        self.fixture(b'{"name":"A","author":"Me","film_simulation":"Velvia","iso":800}')
        live=self.f.h.alloc(4096)
        self.assertGreaterEqual(self.call('recipes_capture',live,self.text('Live'),0),0)
        self.f.h.write(live+4+9*4,struct.pack('<i',2))  # RECIPE_SHARPNESS
        self.assertEqual(self.call('recipes_write',0,live),0);self.assertEqual(self.drain(),0)
        saved=self.document();self.assertEqual((saved['name'],saved['author']),('A','Me'))
        self.assertEqual(saved['sharpness'],2)

    def test_move_to_favorite_hidden_and_library(self):
        self.fixture(extra={'FUJIMOD/RECIPES/B.JSN':b'{"name":"B","film_simulation":"Astia"}'})
        b=self.index('B.JSN')
        self.assertEqual(self.call('recipes_move_to',b,1,2),0);self.assertEqual(self.drain(),0)
        self.assertEqual(self.mapping()['c2'],'B.JSN');self.assertEqual((self.place(b),self.slot(b)),(1,2))
        self.assertEqual(self.call('recipes_move_to',b,2,0),0);self.assertEqual(self.drain(),0)
        self.assertNotIn('c2',self.mapping());self.assertEqual(self.place(b),2)
        self.assertIn('B.JSN',self.marks().get('hidden',''))
        self.assertEqual(self.call('recipes_move_to',b,0,0),0);self.assertEqual(self.drain(),0)
        self.assertEqual(self.place(b),0);self.assertNotIn('B.JSN',self.marks().get('hidden',''))

    def test_move_to_an_occupied_slot_moves_the_old_file_to_library(self):
        self.fixture(extra={'FUJIMOD/RECIPES/B.JSN':b'{"name":"B","film_simulation":"Astia"}'})
        b=self.index('B.JSN')
        self.assertEqual(self.call('recipes_move_to',b,1,1),0);self.assertEqual(self.drain(),0)
        self.assertEqual(self.mapping()['c1'],'B.JSN')
        self.assertEqual(self.place(self.index('A.JSN')),0)


    def test_erase_hidden_skips_protected(self):
        self.fixture(extra={
            'FUJIMOD/RECIPES/B.JSN':b'{"name":"B"}',
            'FUJIMOD/RECIPES/P.JSN':b'{"name":"P","protected":true}',
            'FUJIMOD/SETTINGS.JSN':b'{"recipes":{"stock_imported":true},"recipe_marks":{"hidden":"B.JSN P.JSN"}}'})
        self.assertEqual(self.call('recipes_erase_hidden'),0);self.assertEqual(self.drain(),0)
        files=self.s.files();self.assertNotIn('FUJIMOD/RECIPES/B.JSN',files)
        self.assertIn('FUJIMOD/RECIPES/P.JSN',files)
        self.assertEqual(self.marks().get('hidden'),'P.JSN')

    def test_request_decodes_a_library_file_into_the_working_entry(self):
        self.fixture(extra={'FUJIMOD/RECIPES/D.JSN':b'{"name":"D","film_simulation":"Astia"}'})
        d=self.index('D.JSN');before=self.status()[3]
        self.assertFalse(self.call('recipes_recipe',d))
        self.assertEqual(self.call('recipes_request',d),0)
        self.assertEqual(self.drain(),0)
        self.assertTrue(self.call('recipes_recipe',d))
        self.assertGreater(self.status()[3],before)


    def test_current_and_active_survive_power_on(self):
        self.fixture()
        self.assertEqual(self.status()[9],0)
        self.restart()
        self.assertEqual(self.status()[9],0)
        self.assertEqual(self.status()[4],1)
        self.assertEqual(self.f.h.read(self.symbols['recipes_loaded_file'],13).split(b'\0')[0],b'A.JSN')


    def test_filename_has_room_for_255_files(self):
        self.fixture()
        buffer=self.f.h.alloc(13)
        self.assertEqual(self.call('recipes_filename',self.text('X'),0,buffer),0)
        self.assertEqual(self.f.h.read(buffer,13).split(b'\0')[0],b'X000.JSN')
        self.assertEqual(self.call('recipes_filename',self.text('X'),254,buffer),0)
        self.assertEqual(self.f.h.read(buffer,13).split(b'\0')[0],b'X254.JSN')


    def settings_word(self,word):
        return struct.unpack('<I',self.f.h.read(self.symbols['recipes_settings']+word*4,4))[0]


    def test_late_settings_publish_from_a_removed_card_holds_the_next_cards_saves(self):
        self.fixture();self.remove()
        other={'FUJIMOD/RECIPES/B.JSN':b'{"name":"B"}',
               'FUJIMOD/SETTINGS.JSN':b'{"recipes":{"stock_imported":true,"c3":"B.JSN"}}'}
        self.s.replace_files(other);self.s.set_available(True)
        # lib/settings finishing the earlier card's document load after the
        # removal: recipes_settings.applied (word 6) must not release saves.
        self.s.call(self.settings_word(6),(1,))
        self.call('FM_NativeSettingsRequestSave',self.symbols['recipes_settings'],0)
        for _ in range(40):
            self.call('x70_settings_tick',self.symbols['recipes_settings']);self.s.pump()
        self.assertEqual(json.loads(self.s.read_file('C:/FUJIMOD/SETTINGS.JSN'))['recipes'],{'stock_imported':True,'c3':'B.JSN'})


if __name__=='__main__':
    unittest.main()
