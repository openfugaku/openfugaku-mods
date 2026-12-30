"""SETTING CONTROL: a GLOBAL setting is never touched by custom settings and its
file value is kept; a FROM CUSTOM SETTING one is captured, recalled and compared.

Runs compiled C with the existing stock-settings fixture. No USB.
"""
import json
from pathlib import Path
import struct
import sys

from decomp.mods.recipes.tests import test_core as core

# enum fm_custom_setting_id and the custom.value[] offsets of the two settings used here.
HALATION, DATE_STAMP = 2, 9
IDS = {HALATION: 'halation', DATE_STAMP: 'date_stamp'}
HALATION_VALUES, DATE_STAMP_VALUES = core.CUSTOM+4, core.CUSTOM+16
HALATION_FIELD, DATE_STAMP_FIELD = 1 << (22+HALATION), 1 << (22+DATE_STAMP)


class SettingControlTests(core.stock.StockRecipeTestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = core.film.modtest.runtime('recipes')
        cls.manifest = core.film.modtest.load_manifest(cls.build)
        cls.symbols = {s['name']: int(s['address'], 16) for s in cls.manifest['symbols']}

    mod_fixture = core.CoreTests.mod_fixture
    call = core.CoreTests.call
    setUp = core.CoreTests.setUp
    string = core.CoreTests.string
    parse = core.CoreTests.parse
    format = core.CoreTests.format
    custom_values = core.CoreTests.custom_values

    def control(self, f, setting, is_global=None):
        """The row's value, set through the setting_control section's own
        decoder: the fixture's mod image is read-only to the test."""
        if is_global is not None:
            text = json.dumps({IDS[setting]: 'global' if is_global else 'from_custom_setting'})
            decode = f.get(f.sym['FM_CustomSetting_controlSettings'] + 8)   # struct x70_settings_file.decode
            result = f.h.call(decode, (self.string(f, text), len(text)), max_instructions=1_000_000,
                              record_stores=True, cpsr=0xd3)
            self.assertIsNone(result['failure'], result['failure'])
        return self.call(f, 'FM_CustomSetting_isGlobal', (setting,))

    def stamp(self, f):
        return tuple(f.get(f.sym[name]) for name in
                     ('date_stamp_on', 'date_stamp_style', 'date_stamp_format', 'date_stamp_corner'))

    def halation(self, f):
        return f.get(f.sym['halation_strength']), f.get(f.sym['halation_color'])

    def recipe(self, f, **values):
        status, r, _ = self.parse(f, dict(name='Control', **values))
        self.assertEqual(status, 0, values)
        return r

    def test_rows_start_at_their_defaults(self):
        f = self.mod_fixture()
        self.assertEqual(self.call(f, 'FM_CustomSetting_controlled', (HALATION,)), 1)
        self.assertEqual(self.call(f, 'FM_CustomSetting_controlled', (DATE_STAMP,)), 0)
        self.assertEqual((self.control(f, HALATION), self.control(f, DATE_STAMP)), (0, 1))

    def test_a_global_setting_is_not_recalled_compared_or_captured(self):
        f = self.mod_fixture()
        self.call(f, 'FM_CustomSetting_controlled', (DATE_STAMP,))
        stamped = dict(date_stamp='on', date_stamp_style='yellow', date_stamp_format='time', date_stamp_corner='left')
        r = self.recipe(f, **stamped)
        self.assertEqual(self.custom_values(f, r, DATE_STAMP_VALUES, 4), (1, 2, 3, 1), 'the file is still read')
        self.assertEqual(self.call(f, 'recipes_apply', (r, 0)), 0)
        self.assertEqual(self.stamp(f), (0, 0, 0, 0), 'recall leaves the stamp alone')
        self.assertEqual(core.edited_fields(self, f, r) & DATE_STAMP_FIELD, 0)
        captured = f.h.alloc(core.RECIPE_SIZE)
        self.call(f, 'recipes_capture', (captured, self.string(f, 'Captured'), 0))
        self.assertEqual(self.custom_values(f, captured, DATE_STAMP_VALUES, 4), (0, 0, 0, 0))

    def test_a_saved_file_keeps_the_value_of_a_global_setting(self):
        f = self.mod_fixture()
        self.call(f, 'FM_CustomSetting_controlled', (DATE_STAMP,))
        source = dict(name='Control', date_stamp='on', date_stamp_style='white', halation_strength='weak')
        r = self.recipe(f, **{k: v for k, v in source.items() if k != 'name'})
        captured = f.h.alloc(core.RECIPE_SIZE)
        self.call(f, 'recipes_capture', (captured, self.string(f, 'Control'), 0))
        saved = json.loads(self.format(f, captured, json.dumps(source)))
        self.assertEqual(saved['date_stamp'], {'enabled': True, 'style': 'white'})
        self.assertNotIn('halation', saved, 'a controlled setting takes the live value (OFF)')
        self.assertIsNotNone(r)

    def test_from_custom_setting_recalls_compares_and_captures(self):
        f = self.mod_fixture()
        self.control(f, DATE_STAMP, 0)
        self.assertEqual(self.call(f, 'FM_CustomSetting_controlled', (DATE_STAMP,)), 1)
        r = self.recipe(f, date_stamp='on', date_stamp_style='yellow', date_stamp_format='time', date_stamp_corner='left')
        plain = self.recipe(f)
        self.assertEqual(core.edited_fields(self, f, r) & DATE_STAMP_FIELD, DATE_STAMP_FIELD)
        self.assertEqual(self.call(f, 'recipes_apply', (r, 0)), 0)
        self.assertEqual(self.stamp(f), (1, 2, 3, 1))
        self.assertEqual(core.edited_fields(self, f, r) & DATE_STAMP_FIELD, 0)
        rows = f.h.alloc(4*28)
        self.assertEqual(self.call(f, 'recipes_custom_rows', (plain, r, core.fields_arg(f, DATE_STAMP_FIELD), rows)), 4)
        captured = f.h.alloc(core.RECIPE_SIZE)
        self.call(f, 'recipes_capture', (captured, self.string(f, 'Captured'), 0))
        self.assertEqual(self.custom_values(f, captured, DATE_STAMP_VALUES, 4), (1, 2, 3, 1))
        saved = json.loads(self.format(f, captured))
        self.assertEqual((saved['date_stamp']['enabled'], saved['date_stamp']['format']), (True, 'time'))
        self.assertEqual(self.call(f, 'recipes_apply', (plain, 0)), 0)
        self.assertEqual(self.stamp(f), (0, 0, 0, 0), 'a file without the keys holds the defaults')

    def test_a_look_setting_set_global_stays_as_the_menu_left_it(self):
        f = self.mod_fixture()
        strong = self.recipe(f, halation_strength='strong', halation_color='red')
        self.assertEqual(self.call(f, 'recipes_apply', (strong, 0)), 0)
        self.assertEqual(self.halation(f), (3, 2))
        self.control(f, HALATION, 1)
        off = self.recipe(f)
        self.assertEqual(self.call(f, 'recipes_apply', (off, 0)), 0)
        self.assertEqual(self.halation(f), (3, 2), 'GLOBAL: the next recall does not turn halation off')
        self.assertEqual(core.edited_fields(self, f, off) & HALATION_FIELD, 0)
