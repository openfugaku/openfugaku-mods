"""A recipe's saved value is the value it applies, with a named NR extension.

The declared stock-choice fixture extends stock NOISE REDUCTION (0x175) with
two named keys, as the noise-reduction mod's NR OFF does. Real SD I/O; only
the unbooted external strobe endpoint is a boundary.
"""
import json
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile

MODS=Path(__file__).resolve().parents[2]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.emulator.fixtures.x70_110_storage import X70StorageFixture

NR=10                      # recipes.h RECIPE_NR
NR_SETTING=0x175
NR_FIELD=0x4a0             # ui_input_settings.noise_reduction
PLUS_TWO,MINUS_TWO=4,0     # stock NR keys
ALTERNATE=7                # the fixture's second named key
NONE=0x7ffffffe            # X70_MOD_VALUE_NONE
SETTINGS=b'{"recipes":{"stock_imported":true}}'


def recipe(name,**fields):
    return json.dumps({'name':name,'film_simulation':'Provia',**fields}).encode()


class RecipeStockChoiceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(MODS/'lib/resources/tests/stock-choice-fixture')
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
        # FM_BootSettings registered the extension before this fixture's storage
        # existed; restart its document so it loads from the installed card.
        self.call('x70_settings_start',self.symbols['x70_stock_choice_settings'],300)
        self.call('recipes_boot')
        self.drain()
        self.assertEqual(self.word('stock_choice_fixture_status'),0)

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
            if not self.word('recipes_status') and self.call('x70_settings_loaded',self.symbols['x70_stock_choice_settings']):break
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

    def nr(self):
        """The stock NR key and the extension's key that would be shot."""
        return self.f.get(self.symbols['ui_input_settings']+NR_FIELD),self.word('stock_choice_fixture_value')

    def edit(self,index,key,choice):
        self.assertEqual(self.call('recipes_edit_value',index,key,choice),0)
        self.assertEqual(self.drain(),0)

    def test_edited_nr_replaces_the_named_extension_in_the_file_and_the_shot(self):
        # A recipe saved with the named extension (as NR OFF): stock fallback -2.
        self.boot({'FUJIMOD/RECIPES/A.JSN':recipe('A',high_iso_nr=-2,
            stock_choices={'values':[{'setting':'noise_reduction','value':'alternate'}]})})
        a=self.index('A.JSN')
        self.assertEqual(self.load(a),0)
        self.assertEqual(self.nr(),(MINUS_TWO,ALTERNATE))
        self.edit(a,NR,0)  # +2
        saved=self.saved('A.JSN')
        self.assertEqual(saved['noise_reduction'],2)
        self.assertNotIn('noise_reduction',json.dumps(saved.get('stock_choices',{})))
        # An EDIT writes the file; the shot keeps the live extension.
        self.assertEqual(self.nr(),(MINUS_TWO,ALTERNATE))
        self.assertNotEqual(self.call('recipes_edited',self.call('recipes_catalog_recipe',a)),0)
        # RESET applies the edited file.
        self.assertEqual(self.call('recipes_reset_changes'),0)
        self.assertEqual(self.nr(),(PLUS_TWO,NONE))
        self.assertEqual(self.call('recipes_edited',self.call('recipes_catalog_recipe',a)),0)
        # After another live value, reset restores the saved one.
        self.call('ui_apply_setting',NR_SETTING,ALTERNATE)
        self.assertEqual(self.call('recipes_reset_changes'),0)
        self.assertEqual(self.nr(),(PLUS_TWO,NONE))

    def test_edited_nr_replaces_a_stock_fallback(self):
        self.boot({'FUJIMOD/RECIPES/A.JSN':recipe('A',high_iso_nr=-2,
            stock_choices={'values':[{'setting':'noise_reduction','stock':MINUS_TWO}]})})
        a=self.index('A.JSN')
        self.assertEqual(self.load(a),0)
        self.edit(a,NR,0)
        self.assertEqual(self.saved('A.JSN')['noise_reduction'],2)
        self.assertNotIn('noise_reduction',json.dumps(self.saved('A.JSN').get('stock_choices',{})))
        self.assertEqual(self.call('recipes_reset_changes'),0)
        self.assertEqual(self.nr(),(PLUS_TWO,NONE))

    def test_a_stale_stock_fallback_never_overrides_the_saved_value(self):
        # Written by an earlier build: the ordinary value was edited, the
        # snapshot kept the old stock fallback.
        self.boot({'FUJIMOD/RECIPES/A.JSN':recipe('A',high_iso_nr=2,
            stock_choices={'values':[{'setting':'noise_reduction','stock':MINUS_TWO}]})})
        a=self.index('A.JSN')
        self.call('ui_apply_setting',NR_SETTING,ALTERNATE)
        self.assertEqual(self.load(a),0)
        self.assertEqual(self.nr(),(PLUS_TWO,NONE))
        self.assertEqual(self.call('recipes_edited',self.call('recipes_catalog_recipe',a)),0)

    def test_edited_nr_replaces_a_live_extension_the_recipe_never_named(self):
        self.boot({'FUJIMOD/RECIPES/A.JSN':recipe('A',high_iso_nr=0)})
        a=self.index('A.JSN')
        self.assertEqual(self.load(a),0)
        # An unsaved live change to the loaded recipe: the extension's key.
        self.call('ui_apply_setting',NR_SETTING,ALTERNATE)
        self.assertEqual(self.nr()[1],ALTERNATE)
        self.edit(a,NR,0)  # +2
        self.assertEqual(self.saved('A.JSN')['noise_reduction'],2)
        self.assertNotIn('noise_reduction',json.dumps(self.saved('A.JSN').get('stock_choices',{})))
        self.assertEqual(self.nr()[1],ALTERNATE)
        self.assertEqual(self.call('recipes_reset_changes'),0)
        self.assertEqual(self.nr(),(PLUS_TWO,NONE))

if __name__=='__main__':unittest.main()
