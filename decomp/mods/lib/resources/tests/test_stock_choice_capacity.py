"""Native stock-choice ownership, exact exhaustion and atomic rollback."""
import json
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile
LIB=Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture

# settings_stock_choices_values_item_t: setting and value names, then stock.
STOCK_NAME=json.loads((LIB.parent/'settings/schemas/stock_choices.schema.json').read_text())[
    'properties']['values']['items']['properties']['setting']['maxLength']+1
STOCK_ITEM=2*STOCK_NAME+4

OWNERS = ('capacity_first', 'capacity_second', 'capacity_third',
          'capacity_fourth', 'capacity_fifth', 'capacity_sixth')

class Capacity(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB / 'tests/stock-choice-capacity')
        with (cls.build/'mods.elf').open('rb') as stream:
            elf=ELFFile(stream)
            cls.symbols={s.name:s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()}
            cls.sizes={s.name:s['st_size'] for s in elf.get_section_by_name('.symtab').iter_symbols()}
            cls.declarations=modtest.mod.check_stock_choice_persistence((cls.build/'mods.elf').read_bytes())

    def setUp(self):
        self.f=NativeFixture(self.build)
        self.h=self.f.h
        self.call('x70_settings_profile_boot')
        self.assertEqual(self.h.read(self.symbols['capacity_status'],24),bytes(24))
        owner_ids = {struct.unpack('<I', self.h.read(self.symbols[name], 4))[0] for name in OWNERS}
        self.declared = [row for row in self.declarations if row['setting'] in owner_ids]
        self.assertEqual(len(self.declared),6)

    def tearDown(self):self.h.board.close()

    def call(self,name,*args):return self.f.call(self.symbols[name],args)
    def values(self):return struct.unpack('<6I',self.h.read(self.symbols['capacity_values'],24))

    def registry(self):
        return tuple(self.h.read(self.symbols[name], self.sizes[name])
                     for name in ('x70_stock_choices', 'x70_stock_override_ids'))

    def declaration(self,setting,key):
        # Explicit inbound API data; no production declaration bypass or
        # replacement of guest results, callbacks, storage or completion.
        size=self.sizes['capacity_first'];self.assertEqual(size,48)
        raw=bytearray(self.h.read(self.symbols['capacity_first'],size))
        struct.pack_into('<I',raw,0,setting)
        name=self.h.alloc(len(key)+1,data=key.encode()+b'\0')
        struct.pack_into('<I',raw,12,name)
        return self.h.alloc(size,data=raw)

    def test_six_owners_capture_restore_and_invalid_sixth_is_atomic(self):
        snapshot=self.symbols['capacity_snapshot']
        self.call('x70_stock_choice_capture',snapshot,0)
        registered = [address for address, in struct.iter_unpack('<I', self.registry()[0]) if address]
        self.assertEqual(struct.unpack('<Q',self.h.read(snapshot,8))[0],len(registered))
        self.assertTrue({self.symbols[name] for name in OWNERS} <= set(registered))
        sixth = registered.index(self.symbols['capacity_sixth'])
        for row in self.declared:self.call('x70_stock_override_apply',row['setting'],7)
        self.assertEqual(self.values(),(7,)*6)
        bad=self.h.alloc(self.sizes['capacity_snapshot'],data=self.h.read(snapshot,self.sizes['capacity_snapshot']))
        self.h.write(bad+8+sixth*STOCK_ITEM+STOCK_NAME,b'unknown\0')
        self.assertEqual(self.call('x70_stock_choice_restore',bad,0,0),0xffffffea)
        self.assertEqual(self.values(),(7,)*6)
        self.assertEqual(self.call('x70_stock_choice_restore',snapshot,0,0),0)
        self.assertEqual(self.values(),(6,)*6)

    def test_full_registry_and_duplicate_id_or_name_cannot_replace_any_owner(self):
        before = self.registry()
        slots = [setting for setting, in struct.iter_unpack('<I', before[1])]
        unused = (setting for setting in range(0x176, 0x7000) if setting not in slots)
        self.assertIn(0, slots)
        new_setting = next(unused)
        self.assertNotEqual(self.call('x70_stock_choice_enroll',self.declaration(0x19a,'different_name')),0)
        self.assertNotEqual(self.call('x70_stock_choice_enroll',self.declaration(new_setting,'film_simulation')),0)
        self.assertEqual(self.registry(), before)

        owners = []
        for index, setting in enumerate(slots):
            if setting == 0:
                owner = self.declaration(new_setting, f'capacity_fixture_filler_{index}')
                self.assertEqual(self.call('x70_stock_choice_enroll', owner), 0)
                owners.append((index, owner, new_setting))
                new_setting = next(unused)
        full = self.registry()
        pointers = [address for address, in struct.iter_unpack('<I', full[0])]
        identifiers = [setting for setting, in struct.iter_unpack('<I', full[1])]
        self.assertNotIn(0, pointers)
        for index, owner, setting in owners:
            self.assertEqual((pointers[index], identifiers[index]), (owner, setting))
        self.assertNotEqual(self.call('x70_stock_choice_enroll',
                                      self.declaration(new_setting,'capacity_fixture_overflow')),0)
        self.assertEqual(self.registry(), full)
        self.assertEqual(self.values(),(6,)*6)

    def test_all_six_owners_use_actual_native_current_apply_profile_and_lookup_gates(self):
        packed=self.h.read(0xc9bef0,0x170c)
        for row in self.declared:
            setting=row['setting']
            self.assertEqual(self.call('ui_setting_current_value',setting),6,row['settings_key'])
            self.call('ui_apply_setting',setting,7)
            self.assertEqual(self.call('ui_setting_current_value',setting),7,row['settings_key'])
            self.assertEqual(self.call('ui_setting_lookup_available',0,setting,7),1,row['settings_key'])
            self.call('ui_setting_set_current_profile_value',setting,7,0)
        self.assertEqual(self.values(),(7,)*6)
        self.assertEqual(self.h.read(0xc9bef0,0x170c),packed)


if __name__=='__main__':unittest.main()
