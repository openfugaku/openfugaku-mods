"""Recipes store and apply the exact tone values of the tone-steps mod.

HIGHLIGHT and SHADOW in 0.5 steps and COLOR from -4 to +4 are numbers in the
recipe file. Loading applies the extension rather than its clamped stock value,
saving writes the same number back, and files written before the extension
load unchanged. Real SD I/O; only the unbooted external strobe endpoint is a
boundary.
"""
import json
from pathlib import Path
import struct
import sys
import unittest
from elftools.elf.elffile import ELFFile

MODS=Path(__file__).resolve().parents[2]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.emulator.fixtures.x70_110_storage import X70StorageFixture

HIGHLIGHT,SHADOW,COLOR=6,7,8      # recipes.h keys
FIELDS=(0x644,0x648,0x94)         # ui_input_settings HIGHLIGHT, SHADOW, COLOR
NONE=0x7ffffffe                   # X70_MOD_VALUE_NONE
COLOR_ENUM={-2:4,-1:5,0:0,1:3,2:2}
SETTINGS=b'{"recipes":{"stock_imported":true}}'


def recipe(name,**fields):
    return json.dumps({'name':name,'film_simulation':'Provia',**fields}).encode()


class RecipeToneTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('recipes')
        cls.symbols=modtest.mod.build.read_symbols('app')
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})

    def boot(self,files):
        files={'FUJIMOD/SETTINGS.JSN':SETTINGS,**files}
        def storage(fixture):fixture.storage=X70StorageFixture(fixture.h,files)
        self.f=NativeFixture(self.build,max_instructions=6_000_000,
            extra_sections=('overlay4a','overlay4b'),
            extra_ram_fixture=((0xcc74c0,struct.pack('<2I',0x60880,0xf0860)),),native_setup=storage)
        self.storage=self.f.storage
        # As test_storage.py: the isolated caller has no external strobe endpoint.
        self.protocol_boundaries={0x944568,0x94424c}
        for address in self.protocol_boundaries:
            self.f.h.stub(address,0,label='Unbooted external strobe protocol endpoint')
        self.protocol_boundaries=set(self.f.h._breakpoints)
        self.f.put(self.symbols['ui_input_settings'],0x21)  # Explicit PSAM caller mode.
        self.f.put(self.symbols['frame_policy']+0xce08,3)
        self.f.h.write(self.symbols['ui_current_operation_status']+140,struct.pack('<H',4))
        self.f.put(0xc64ef0+128,1)
        for init in modtest.load_manifest(self.build)['inits']:
            if init['stage']=='late':self.storage.call(int(init['address'],16),())
        self.call('recipes_boot')
        self.drain()
        
    def call(self,name,*args):
        value=self.storage.call(self.symbols[name],args)
        return value if value<0x80000000 else value-0x100000000

    def word(self,name):return self.f.get(self.symbols[name])
    def text(self,text):
        raw=text.encode()+b'\0'
        return self.f.h.alloc(len(raw),data=raw)

    def drain(self):
        for _ in range(400):
            self.call('x70_settings_tick',self.symbols['x70_stock_choice_settings']);self.storage.pump()
            self.call('x70_settings_tick',self.symbols['recipes_settings']);self.storage.pump()
            self.call('recipes_tick');self.storage.pump()
            if not self.word('recipes_status') and self.call('x70_settings_loaded',self.symbols['recipes_settings']):break
        else:self.fail('Settings/recipe card jobs did not complete')
        self.assertEqual(set(self.f.h._breakpoints),self.protocol_boundaries,'No storage substitutions permitted')
        return struct.unpack('<i',self.f.h.read(self.symbols['recipes_status']+8,4))[0]

    def index(self,file):
        return self.call('recipes_find_file',self.text(file))

    def load(self,index):
        """SELECT AS CURRENT and complete a request for a non-resident file."""
        rc=self.call('recipes_select',index)
        if rc<0:return rc
        if self.drain()<0:return -1
        self.call('recipes_select_finish')
        return 0 if self.call('recipes_current')==index else -1

    def saved(self,file):
        return json.loads(self.storage.read_file('C:/FUJIMOD/RECIPES/'+file))

    def tones(self):
        """(live extension key, stock input) per axis."""
        keys=struct.unpack('<3I',self.f.h.read(self.symbols['tone_steps_live_keys'],12))
        return tuple((key,self.f.get(self.symbols['ui_input_settings']+field)) for key,field in zip(keys,FIELDS))

    def inputs(self):
        base=self.symbols['ui_input_settings']
        return [hex(self.f.get(base+o)) for o in (0x644,0x648,0x94)]

    def edit(self,index,key,choice):
        self.assertEqual(self.call('recipes_edit_value',index,key,choice),0)
        self.assertEqual(self.drain(),0)

    def test_load_applies_the_exact_values(self):
        self.boot({'FUJIMOD/RECIPES/A.JSN':recipe('A',highlight=-0.5,shadow=1.5,color=4)})
        a=self.index('A.JSN')
        self.assertEqual(self.load(a),0)
        # Extension keys 8 (-0.5), 6 (+1.5), 6 (+4) over the stock values nearest zero, +2.
        self.assertEqual(self.tones(),((8,2),(6,1),(6,COLOR_ENUM[2])),self.inputs())
        self.assertEqual(self.call('recipes_edited',self.call('recipes_catalog_recipe',a)),0)

    def test_every_extension_value_loads_and_saves_as_its_number(self):
        values=((HIGHLIGHT,'highlight',(1.5,.5,-.5,-1.5)),(SHADOW,'shadow',(1.5,.5,-.5,-1.5)),(COLOR,'color',(4,3,-3,-4)))
        self.boot({'FUJIMOD/RECIPES/A.JSN':recipe('A')})
        a=self.index('A.JSN')
        self.assertEqual(self.load(a),0)
        for key,name,numbers in values:
            for choice,number in enumerate(numbers):
                self.edit(a,key,5+choice)
                saved=self.saved('A.JSN')
                self.assertEqual(saved[name],number)
                self.assertNotIn(name,json.dumps(saved.get('stock_choices',{})))
                self.assertEqual(self.call('recipes_reset_changes'),0)
                axis=key-HIGHLIGHT
                self.assertEqual(self.tones()[axis][0],6+choice,(name,number))

    def test_a_stock_value_replaces_an_extension(self):
        self.boot({'FUJIMOD/RECIPES/A.JSN':recipe('A',highlight=1.5,color=-3)})
        a=self.index('A.JSN')
        self.assertEqual(self.load(a),0)
        self.assertEqual((self.tones()[0][0],self.tones()[2][0]),(6,9-1))
        self.edit(a,HIGHLIGHT,0)   # +2
        self.edit(a,COLOR,4)       # -2
        saved=self.saved('A.JSN')
        self.assertEqual((saved['highlight'],saved['color']),(2,-2))
        self.assertEqual(self.call('recipes_reset_changes'),0)
        self.assertEqual((self.tones()[0][0],self.tones()[2][0]),(0,4))  # stock keys +2 and -2

    def test_files_from_before_the_extension_load_unchanged(self):
        self.boot({'FUJIMOD/RECIPES/A.JSN':recipe('A',highlight=-1,shadow=2,color=-2)})
        a=self.index('A.JSN')
        self.assertEqual(self.load(a),0)
        self.assertEqual(self.tones(),((3,3),(0,0),(4,4)))  # stock keys: -1, +2, -2

    def test_out_of_range_and_off_grid_values_are_refused(self):
        self.boot({'FUJIMOD/RECIPES/A.JSN':recipe('A',highlight=0.25),
                   'FUJIMOD/RECIPES/B.JSN':recipe('B',color=5),
                   'FUJIMOD/RECIPES/C.JSN':recipe('C',shadow=4.5)})
        before=self.tones()
        for name in ('A.JSN','B.JSN','C.JSN'):
            self.assertNotEqual(self.load(self.index(name)),0,name)
        self.assertEqual(self.tones(),before)

    def test_sharpness_and_nr_below_minus_two_keep_the_number_and_apply_minus_two(self):
        # Neither setting has a step below -2 on this body (SHARPNESS -2 already
        # has a zero gain factor), so the file keeps the number and -2 is applied.
        self.boot({'FUJIMOD/RECIPES/A.JSN':recipe('A',sharpness=-4,high_iso_nr=-3)})
        a=self.index('A.JSN')
        self.assertEqual(self.load(a),0)
        base=self.symbols['ui_input_settings']
        self.assertEqual((self.f.get(base+0x70),self.f.get(base+0x4a0)),(0,0))
        self.assertEqual(self.call('recipes_edited',self.call('recipes_catalog_recipe',a)),0)
        self.edit(a,HIGHLIGHT,0)
        saved=self.saved('A.JSN')
        self.assertEqual((saved['sharpness'],saved['noise_reduction'],saved['highlight']),(-4,-3,2))
        self.boot({'FUJIMOD/RECIPES/B.JSN':recipe('B',sharpness=-5)})
        self.assertNotEqual(self.load(self.index('B.JSN')),0)
