"""CURRENT: the loaded file, unsaved changes, save/reset and auto-update.

The fixture is the v3 storage card from test_storage: CSETTING/A.JSN is
CURRENT and C1. Tests call the Current API directly; menu navigation and
the native page layout live with the Menu part.
"""
import json
import struct
import unittest

from decomp.mods.recipes.tests import test_storage as storage


FILM = 0x19a
SHARPNESS = 0x1b0
ISO = 0x1db
SHARPNESS_KEY = 9


class CurrentTests(unittest.TestCase):
    fixture = storage.RecipeStorageTests.fixture
    call = storage.RecipeStorageTests.call
    text = storage.RecipeStorageTests.text
    drain = storage.RecipeStorageTests.drain
    status = storage.RecipeStorageTests.status
    catalog = storage.RecipeStorageTests.catalog
    index = storage.RecipeStorageTests.index
    mapping = storage.RecipeStorageTests.mapping
    document = storage.RecipeStorageTests.document

    @classmethod
    def setUpClass(cls):
        storage.RecipeStorageTests.setUpClass.__func__(cls)

    def differences(self, index):
        """recipes_differences' set of fields, as one little-endian integer."""
        p = self.f.h.alloc(64, data=bytes(64))
        changed = self.call('recipes_differences', index, p)
        mask = int.from_bytes(self.f.h.read(p, 64), 'little')
        self.assertEqual(changed, int(mask != 0))
        return mask

    def live(self, setting):
        return self.call('ui_profile_setting_read', setting, 0, 0, 7)

    def set_live(self, setting, value):
        return self.call('ui_profile_setting_write', setting, value, 0, 7)

    def apply_setting(self, setting, code):
        """Set a live value and deliver the event stock apply emits."""
        raw = self.call('uicom_map_setting_code', setting, code, 3, 1)
        self.call('ui_profile_setting_write', setting, raw, 0, 7)
        event = self.f.h.alloc(8, data=struct.pack('<2I', setting, raw & 0xffffffff))
        return self.call('FM_SettingApplied_emit', event)

    def recipe(self, file='A.JSN'):
        return self.call('recipes_recipe', self.index(file))

    def settle_settings(self):
        """Complete the settings write that unselect and auto-update request."""
        for _ in range(40):
            self.call('x70_settings_tick', self.symbols['recipes_settings'])
            self.s.pump()

    def finish_select(self):
        self.assertEqual(self.drain(), 0)
        self.assertEqual(self.call('recipes_select_finish'), 0)

    def test_current_is_the_persisted_file(self):
        self.fixture()
        self.assertEqual(self.call('recipes_current'), self.index('A.JSN'))
        self.assertEqual(self.status()[9], self.index('A.JSN'))

    def test_select_applies_the_file_and_persists_current(self):
        self.fixture(extra={'FUJIMOD/CSETTING/B.JSN':
                            b'{"name":"B","film_simulation":"Astia","iso":200,"sharpness":2}'})
        a, b = self.index('A.JSN'), self.index('B.JSN')
        self.assertEqual(self.call('recipes_reset_changes'), 0)
        self.assertEqual(self.call('recipes_request', b), 0)
        self.assertEqual(self.drain(), 0)
        film = self.call('recipes_film_code', self.recipe('B.JSN'))
        self.assertEqual(self.call('recipes_select', b), 0)
        self.finish_select()
        self.assertEqual(self.call('recipes_current'), b)
        self.assertEqual(self.status()[9], b)
        self.assertEqual(self.live(FILM), film)
        self.settle_settings()
        self.assertEqual(self.differences(b), 0)
        self.assertEqual(self.mapping()['current'], 'B.JSN')
        self.assertEqual(self.call('recipes_slot', b), 0)

    def test_unselect_leaves_the_live_settings(self):
        self.fixture()
        self.set_live(SHARPNESS, 4)  # +2
        before = self.live(SHARPNESS)
        self.call('recipes_unselect')
        self.settle_settings()
        self.assertEqual(self.call('recipes_current'), -1)
        self.assertEqual(self.status()[9], -1)
        self.assertEqual(self.live(SHARPNESS), before)
        self.assertNotIn('current', self.mapping())

    def test_differences_save_changes_and_reset(self):
        self.fixture()
        a = self.index('A.JSN')
        self.assertEqual(self.call('recipes_reset_changes'), 0)
        self.assertEqual(self.differences(a), 0)
        self.apply_setting(SHARPNESS, 4)  # +2
        mask = self.differences(a)
        self.assertTrue(mask & (1 << SHARPNESS_KEY))
        changed = self.live(SHARPNESS)
        self.assertEqual(self.call('recipes_save_changes'), 0)
        self.assertEqual(self.drain(), 0)
        self.assertEqual(self.document().get('sharpness'), 2)
        self.assertEqual(self.differences(a), 0)
        self.apply_setting(SHARPNESS, 0)  # -2
        self.assertTrue(self.differences(a) & (1 << SHARPNESS_KEY))
        self.assertEqual(self.call('recipes_reset_changes'), 0)
        self.assertEqual(self.live(SHARPNESS), changed)
        self.assertEqual(self.differences(a), 0)

    def test_save_from_current_updates_only_the_selected_fields(self):
        self.fixture(extra={'FUJIMOD/CSETTING/B.JSN':
                            b'{"name":"B","film_simulation":"Astia","sharpness":-2,"color":1}'})
        b = self.index('B.JSN')
        self.assertEqual(self.call('recipes_request', b), 0)
        self.assertEqual(self.drain(), 0)
        self.apply_setting(SHARPNESS, 4)  # +2
        self.apply_setting(0x1af, 4)      # COLOR -2
        color = self.live(0x1af)
        self.assertEqual(self.call('recipes_save_from_current', b,
                                   self.f.h.alloc(64, data=(1 << SHARPNESS_KEY).to_bytes(64, 'little'))), 0)
        self.assertEqual(self.drain(), 0)
        saved = self.document('CSETTING/B.JSN')
        self.assertEqual((saved['name'], saved['sharpness'], saved['color']), ('B', 2, 1))
        self.assertEqual(self.live(0x1af), color)

    def test_edit_value_writes_the_file_only(self):
        self.fixture(extra={'FUJIMOD/CSETTING/B.JSN':
                            b'{"name":"B","film_simulation":"Astia","sharpness":-2}'})
        b = self.index('B.JSN')
        self.assertEqual(self.call('recipes_reset_changes'), 0)
        before = self.live(SHARPNESS)
        self.assertEqual(self.call('recipes_request', b), 0)
        self.assertEqual(self.drain(), 0)
        self.assertTrue(self.call('recipes_edit_open', b))
        count = self.call('recipes_edit_count', SHARPNESS_KEY)
        self.assertGreater(count, 1)
        choice = 0  # +2; B starts at -2
        self.assertEqual(self.call('recipes_edit_value', b, SHARPNESS_KEY, choice), 0)
        self.assertEqual(self.drain(), 0)
        self.assertEqual(self.document('CSETTING/B.JSN')['sharpness'], 2)
        self.assertEqual(self.live(SHARPNESS), before)

    def test_edit_value_refuses_a_protected_file(self):
        self.fixture(b'{"name":"A","film_simulation":"Velvia","protected":true}')
        a = self.index('A.JSN')
        self.assertEqual(self.call('recipes_edit_value', a, SHARPNESS_KEY, 4), -13)

    def test_auto_update_saves_the_applied_stock_setting(self):
        self.fixture()
        self.assertEqual(self.call('recipes_reset_changes'), 0)
        a = self.index('A.JSN')
        self.assertEqual(self.call('recipes_set_auto_update', 1), 0)
        self.assertEqual(self.drain(), 0)
        self.assertEqual(self.f.get(self.symbols['recipes_auto_update']), 1)
        self.apply_setting(SHARPNESS, 4)  # +2
        self.assertEqual(self.drain(), 0)
        self.assertEqual(self.document()['sharpness'], 2)
        self.assertEqual(self.differences(a), 0)

    def test_auto_update_skips_a_protected_current(self):
        self.fixture(b'{"name":"A","film_simulation":"Velvia","protected":true}')
        self.assertEqual(self.call('recipes_set_auto_update', 1), 0)
        self.assertEqual(self.drain(), 0)
        before = self.document().get('sharpness')
        self.apply_setting(SHARPNESS, 4)  # +2
        self.assertEqual(self.drain(), 0)
        self.assertEqual(self.document().get('sharpness'), before)


if __name__ == '__main__':
    unittest.main()
