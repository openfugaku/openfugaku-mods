"""ARM choices/recipes and real SD I/O; unbooted profile service is explicit."""
import json
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile

LIB=Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.emulator.fixtures.x70_110_storage import X70StorageFixture

BACKGROUND_INITIALIZERS={
    ('lib-work','background_arrived'),
    ('lib-settings','background'),
    ('lib-resources/settings','boot'),
    ('lib-resources/settings','bind_bank_choices'),
    ('recipes','recipes_boot'),
}
RECIPES_FAVORITE=1  # recipes.h enum recipes_place
# settings_stock_choices_values_item_t: setting and value names, then stock.
STOCK_NAME=json.loads((LIB.parent/'settings/schemas/stock_choices.schema.json').read_text())[
    'properties']['values']['items']['properties']['setting']['maxLength']+1
STOCK_ITEM=2*STOCK_NAME+4
ISO_PSAM=0x1db      # X70 UI_SETP_ISO_PSAM


class StockChoicePersistenceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build=modtest.runtime(str(LIB/'tests/stock-choice-fixture'))
        cls.symbols=modtest.mod.build.read_symbols('app')
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})

    def boot(self,files=None,before_load=None):
        files={} if files is None else files
        def storage(fixture):
            # The mounted storage fixture initializes the real RTOS clock and timer.
            for name in ('dispatch_get_milliseconds','FM_TimerClock_milliseconds','x70_timer_start'):
                fixture.h.unstub(self.symbols[name])
            fixture.storage=X70StorageFixture(fixture.h,files)
        self.f=NativeFixture(self.build,max_instructions=6_000_000,
            extra_sections=('overlay4a','overlay4b'),
            extra_ram_fixture=((0xcc74c0,struct.pack('<2I',0x60880,0xf0860)),),native_setup=storage)
        self.addCleanup(self.f.h.board.close)
        self.storage=self.f.storage
        # Other mods in the shared build use the effect arena for capture.
        for name in ('x70_effect_arena_reserve','x70_effect_arena_unreserve'):
            if name in self.symbols:
                self.f.h.unstub(self.symbols[name])
        self.profile_service=self.symbols['device_apply_short_request_alternate']
        self.f.h.stub(self.profile_service,0,
            label='Unbooted profile device-service boundary; stock setting controller still executes')
        self.quality_sink=self.symbols['x70_settings_apply_stock']
        def quality(context):
            setting=context.arg(0)
            if setting not in (400,0x175):
                return  # Other recipe fields still execute stock Apply.
            key=context.arg(1)
            self.assertIn(key,range(5),'An extra key must never enter stock persistence')
            if setting==400:
                if key<4:
                    context.write(self.symbols['ui_input_settings']+0x60,struct.pack('<I',int(key in (0,2))))
                context.write(self.symbols['ui_input_settings']+0x6c,struct.pack('<I',2 if key in (2,3) else int(key==4)))
            context.ret(0)
        self.f.h.observe(self.quality_sink,quality,
            label='Isolated stock quality/NR Apply sink; POWER walkthrough executes the stock controller')
        # As in the recipe storage fixture, the external hot shoe is unbooted.
        self.strobe_boundaries={self.symbols[name] for name in (
            'hot_shoe_flash_serial_read','hot_shoe_flash_serial_send')}
        for address in self.strobe_boundaries:
            self.f.h.stub(address,0,label='Unbooted external strobe protocol endpoint')
        self.f.put(self.symbols['ui_input_settings'],0x21)  # PSAM caller mode.
        self.f.put(self.symbols['frame_policy']+0xce08,3)
        self.f.h.write(self.symbols['ui_current_operation_status']+140,struct.pack('<H',4))
        self.f.put(self.symbols['software_timer_state']+128,1)
        initialized=set()
        for init in self.f.manifest['inits']:
            identity=(init['mod'],init['name'])
            if init['stage']=='overlays' and identity in BACKGROUND_INITIALIZERS:
                self.storage.call(int(init['address'],16),())
                initialized.add(identity)
        self.assertEqual(initialized,BACKGROUND_INITIALIZERS)
        if before_load is not None: before_load()
        self.drain()
        self.assertEqual(self.word('stock_choice_fixture_status'),0)
        self.assertEqual(self.word('jpeg_max_status'),0)

    def call(self,name,*args):
        return self.storage.call(self.symbols[name],args)

    def word(self,name):
        return self.f.get(self.symbols[name])

    def text(self,text):
        raw=text.encode()+b'\0'
        return self.f.h.alloc(len(raw),data=raw)

    def drain(self):
        for _ in range(250):
            self.call('x70_settings_tick',self.symbols['x70_stock_choice_settings'])
            self.storage.pump()
            self.call('recipes_tick');self.storage.pump()
            settings=self.symbols['x70_stock_choice_settings']
            if not self.word('recipes_status') and self.call('x70_settings_loaded',settings):
                generation=self.call('stock_choice_fixture_generation')
                if not generation or self.call('stock_choice_fixture_saved'):
                    break
        else:self.fail('Settings/recipe card jobs did not complete')
        self.assertEqual(set(self.f.h._breakpoints),
                         {self.profile_service,self.quality_sink,*self.strobe_boundaries},
                         'No storage substitutions permitted')

    def persist(self):
        generation=self.call('stock_choice_fixture_generation')
        self.assertGreater(generation,0,'The framework must request the save')
        self.drain()
        self.assertEqual(self.call('stock_choice_fixture_saved'),1)

    def test_a_legacy_profile_value_adds_the_entry_it_is_compared_with(self):
        # recipes applies a film saved without a named choice through the
        # extension owning its profile value; recipes_edited must recognize
        # that entry as the applied one.
        self.boot()
        snapshot=self.f.h.alloc(8+6*STOCK_ITEM,data=bytes(8+6*STOCK_ITEM))
        self.assertEqual(self.call('x70_stock_choice_snapshot_add_profile_value',snapshot,0x175,6),1)
        entry=snapshot+8
        self.assertEqual([self.f.h.read(entry+offset,STOCK_NAME).split(b'\0')[0] for offset in (0,STOCK_NAME)],
                         [b'noise_reduction',b'extended'])
        self.assertEqual(self.call('x70_stock_choice_snapshot_add_profile_value',snapshot,0x175,7),0)
        self.assertEqual(self.call('x70_stock_choice_is_profile_value',entry,0x175,6),1)
        self.assertEqual(self.call('x70_stock_choice_is_profile_value',entry,0x175,7),0)
        self.assertEqual(self.call('x70_stock_choice_is_profile_value',entry,0x175,5),0)
        self.assertEqual(self.call('x70_stock_choice_is_profile_value',entry,0x19a,6),0)

    def test_remembered_extra_survives_hidden_effective_value_and_fresh_cpu(self):
        self.boot()
        self.call('ui_apply_setting',0x175,7)
        self.call('stock_choice_fixture_hide',1)
        self.assertNotEqual(self.call('ui_setting_current_value',0x175),7)
        # An unrelated save captures the logical value, not the current fallback.
        self.call('x70_stock_choice_changed',0x175)
        self.persist()
        document=json.loads(self.storage.read_file('C:/FUJIMOD/SETTINGS.JSN'))
        self.assertIn({'setting':'noise_reduction','value':'alternate'},document['stock_choices']['current']['values'])
        self.boot(self.storage.files())
        self.assertEqual(self.word('stock_choice_fixture_value'),7)

    def test_ultra_fine_reloads_on_fresh_cpu_and_is_absent_from_recipes(self):
        self.boot()
        self.call('ui_apply_setting',400,6);self.persist()
        self.assertEqual(self.call('ui_setting_current_value',400),6)
        document=json.loads(self.storage.read_file('C:/FUJIMOD/SETTINGS.JSN'))
        self.assertIn({'setting':'image_quality','value':'ultra_fine'},document['stock_choices']['current']['values'])
        files=self.storage.files()
        self.boot(files)
        self.assertEqual(self.call('ui_setting_current_value',400),6)
        self.assertEqual(self.word('jpeg_max_enabled'),1)
        self.assertEqual(self.call('x70_stock_choice_is_custom',400),0)
        self.assertEqual(self.call('x70_stock_choice_is_custom',0x175),1)
        recipe=self.f.h.alloc(4096);report=self.f.h.alloc(2048)
        self.call('recipes_capture',recipe,self.text('Global quality'),report)
        output=self.f.h.alloc(4096)
        length=self.call('recipes_format',recipe,output,4096)
        saved=json.loads(self.f.h.read(output,length))
        self.assertNotIn('image_quality',json.dumps(saved.get('stock_choices',{})))
        self.call('ui_apply_setting',400,1)
        self.call('recipes_apply',recipe,0)
        self.assertEqual(self.word('jpeg_max_enabled'),0)
        self.call('ui_apply_setting',400,6)
        self.call('recipes_apply',recipe,0)
        self.assertEqual(self.word('jpeg_max_enabled'),1)

    def test_recipe_pins_recall_only_stock_scoped_extensions(self):
        self.boot()
        self.assertEqual(self.call('ui_profile_setting_write',ISO_PSAM,1,0,7),1)  # Live profile, AUTO1.
        for slot in range(1,8):
            self.call('ui_apply_setting',0x175,6+(slot%2))
            self.call('ui_apply_setting',400,6)
            self.assertEqual(self.call('recipes_create',self.text(f'Recipe {slot}'),0,0),0)
            self.persist()
            index=self.call('recipes_catalog_count')-1
            self.assertEqual(self.call('recipes_move_to',index,RECIPES_FAVORITE,slot),0)
            self.drain()
            self.assertEqual(self.word('recipes_status'),0)
            self.assertEqual(self.f.get(self.symbols['recipes_status']+8),0)  # result
            self.assertEqual(self.call('recipes_slot_file',slot),index)
        self.call('ui_apply_setting',400,1)
        for slot in range(1,8):
            index=self.call('recipes_slot_file',slot)
            self.assertEqual(self.call('recipes_request',index),0)
            self.drain()
            self.assertNotEqual(self.call('recipes_recipe',index),0)
            self.call('recipes_qfn_preview',slot-1)
            self.assertEqual(self.call('recipes_recall_commit',slot-1),0)
            self.persist()
            self.assertEqual(self.word('stock_choice_fixture_value'),6+(slot%2))
            self.assertEqual(self.word('jpeg_max_enabled'),0)
            filename=self.f.h.read(self.symbols['recipes_slots']+(slot-1)*13,13).split(b'\0',1)[0].decode()
            saved=json.loads(self.storage.read_file('C:/FUJIMOD/CSETTING/'+filename))
            self.assertEqual([entry for entry in saved['stock_choices']['values']
                              if entry['setting']=='noise_reduction'],[{
                                  'setting':'noise_reduction','value':'alternate' if slot%2 else 'extended'}])
            self.assertNotIn('image_quality',json.dumps(saved))

    def test_stock_custom_copy_round_trips_all_seven_slots_without_global_quality(self):
        self.boot()
        # CUSTOM SET SAVE maps profiles 0..6 to the codes used by stock copy.
        keys=[self.call('uicom_map_setting_code',0x27,slot,1,0) for slot in range(7)]
        self.assertEqual([self.call('uicom_map_setting_code',0x27,key,0,1) for key in keys],list(range(7)))
        self.call('ui_apply_setting',400,6)
        for slot in range(7):
            self.call('ui_apply_setting',0x175,6+slot%2)
            self.call('ui_backup_copy_profile_settings',8,keys[slot],0)
            self.persist()
        document=json.loads(self.storage.read_file('C:/FUJIMOD/SETTINGS.JSN'))['stock_choices']
        for slot in range(7):
            choices=document[f'c{slot+1}']['values']
            self.assertNotIn('image_quality',[value['setting'] for value in choices])
            self.assertEqual([value for value in choices if value['setting']=='noise_reduction'],[{
                'setting':'noise_reduction','value':'alternate' if slot%2 else 'extended'}])
        self.boot(self.storage.files())
        for slot in range(7):
            self.call('ui_backup_copy_profile_settings',keys[slot],8,0)
            self.persist()
            self.assertEqual(self.word('stock_choice_fixture_value'),6+slot%2)
            self.assertEqual(self.word('jpeg_max_enabled'),1)
        self.call('ui_backup_copy_profile_settings',keys[0],8,1)
        self.persist()
        self.assertEqual(self.word('stock_choice_fixture_value'),0x7ffffffe)
        self.assertEqual(self.word('jpeg_max_enabled'),1)

    def test_pending_choice_merges_with_other_boot_values_and_invalid_sections_are_atomic(self):
        snapshot={'current':{'values':[{'setting':'image_quality','value':'ultra_fine'},
                                      {'setting':'noise_reduction','value':'alternate'}]}}
        files={'FUJIMOD/SETTINGS.JSN':json.dumps({'stock_choices':snapshot}).encode()}
        self.boot(files,before_load=lambda:self.call('ui_apply_setting',400,1))
        self.assertEqual(self.word('jpeg_max_enabled'),0)
        self.assertEqual(self.word('stock_choice_fixture_value'),7)
        file=self.symbols['x70_stock_choice_settings']
        bad=json.dumps({'current':{'values':[{'setting':'image_quality','value':'ultra_fine'},
                                            {'setting':'noise_reduction','value':'unknown'}]}})
        self.assertEqual(self.storage.call(self.f.get(file+8),(self.text(bad),len(bad))),0xffffffea)
        self.assertEqual(self.word('jpeg_max_enabled'),0)
        self.assertEqual(self.word('stock_choice_fixture_value'),7)
        bad=json.dumps({'name':'Invalid scope','stock_choices':snapshot['current']})
        self.assertEqual(self.call('recipes_parse',self.f.h.alloc(4096),self.text(bad),len(bad),0),0xffffffea)

    def swap(self,files):
        settings=self.symbols['x70_stock_choice_settings']
        self.storage.set_available(False)
        # The isolated mount has no key task to deliver the debounced removal.
        self.call('FM_CardioQueue_removed')
        self.call('recipes_tick')
        for _ in range(4):
            self.call('x70_settings_tick',settings);self.storage.pump()
        self.assertEqual(self.call('x70_settings_loaded',settings),0)
        self.storage.replace_files(files)
        self.storage.set_available(True);self.call('recipes_tick');self.drain()

    def test_card_swap_loads_the_new_card_choices_instead_of_the_first_card_changes(self):
        self.boot()
        self.call('ui_apply_setting',0x175,6);self.persist()
        other=json.dumps({'stock_choices':{'current':{'values':[
            {'setting':'noise_reduction','value':'alternate'}]}}}).encode()
        self.swap({'FUJIMOD/SETTINGS.JSN':other})
        self.assertEqual(self.word('stock_choice_fixture_value'),7)
        self.assertEqual(self.storage.read_file('C:/FUJIMOD/SETTINGS.JSN'),other)
        self.swap({})
        self.assertNotIn(self.word('stock_choice_fixture_value'),(6,7))
        self.assertNotIn('FUJIMOD/SETTINGS.JSN',self.storage.files())


if __name__=='__main__':unittest.main()
