"""Q/Fn lists C1..C7 and NONE.

The preview transaction still stages the live settings; accepting a
favorite makes its file CURRENT, and NONE leaves the entry settings.
"""
import json
import unittest

from decomp.mods.recipes.tests import test_storage as storage


FILM = 0x19a


class QuickTests(unittest.TestCase):
    fixture = storage.RecipeStorageTests.fixture
    call = storage.RecipeStorageTests.call
    text = storage.RecipeStorageTests.text
    drain = storage.RecipeStorageTests.drain
    status = storage.RecipeStorageTests.status
    catalog = storage.RecipeStorageTests.catalog
    index = storage.RecipeStorageTests.index
    mapping = storage.RecipeStorageTests.mapping

    @classmethod
    def setUpClass(cls):
        storage.RecipeStorageTests.setUpClass.__func__(cls)

    def prepare(self):
        self.fixture(extra={
            'FUJIMOD/CSETTING/B.JSN': b'{"name":"B","film_simulation":"Astia","iso":200}',
            'FUJIMOD/SETTINGS.JSN': b'{"recipes":{"c1":"A.JSN","c7":"B.JSN",'
                                     b'"current":"A.JSN","active":1}}',
        })
        self.assertEqual(self.call('recipes_reset_changes'), 0)
        self.a, self.b = self.index('A.JSN'), self.index('B.JSN')
        self.call('ui_profile_setting_write', FILM, 0, 0, 7)

    def film(self):
        return self.call('ui_profile_setting_read', FILM, 0, 0, 7)

    def requests(self):
        return self.f.get(self.symbols['recipes_menu_load_requests'])

    def settle_settings(self):
        for _ in range(200):
            self.call('x70_settings_tick', self.symbols['recipes_settings'])
            self.s.pump()
            if not self.call('x70_settings_pending'):
                return
        self.fail('Settings write did not complete')

    def test_preview_c1_and_c7_then_cancel_restores_entry(self):
        self.prepare()
        entry = self.film()
        self.call('recipes_qfn_preview', 0)
        self.assertEqual(self.film(), self.call('recipes_film_code', self.call('recipes_recipe', self.a)))
        self.call('recipes_qfn_preview', 6)
        self.assertEqual(self.film(), self.call('recipes_film_code', self.call('recipes_recipe', self.b)))
        self.call('recipes_qfn_cancel')
        self.assertEqual(self.film(), entry)

    def test_commit_c7_applies_the_file_and_makes_it_current(self):
        self.prepare()
        before = self.requests()
        self.call('recipes_qfn_preview', 6)
        self.assertEqual(self.call('recipes_recall_commit', 6), 0)
        self.assertEqual(self.drain(), 0)
        self.assertEqual(self.call('recipes_current'), self.b)
        self.assertEqual(self.status()[4], 7)
        self.settle_settings()
        self.assertEqual(self.mapping()['current'], 'B.JSN')
        self.assertEqual(self.requests(), before + 1)

    def test_commit_none_unselects_and_keeps_the_entry_settings(self):
        self.prepare()
        entry = self.film()
        self.call('recipes_qfn_preview', 7)
        self.assertEqual(self.call('recipes_recall_commit', 7), 0)
        self.assertEqual(self.drain(), 0)
        self.assertEqual(self.call('recipes_current'), -1)
        self.assertEqual(self.film(), entry)
        self.settle_settings()
        self.assertNotIn('current', self.mapping())

    def test_empty_favorite_falls_back_to_the_stock_slot(self):
        # A previously imported SD card keeps its empty favorite slots.
        self.fixture(extra={'FUJIMOD/SETTINGS.JSN':
                            b'{"recipes":{"current":"A.JSN","active":1,"stock_imported":true}}'})
        self.assertEqual(self.call('recipes_current'), self.index('A.JSN'))
        self.assertEqual(self.call('recipes_slot_file', 2), -1)
        before = self.requests()
        self.assertEqual(self.call('recipes_recall_commit', 1), 0)
        self.assertEqual(self.call('recipes_current'), -1)
        self.assertEqual(self.requests(), before + 1)


if __name__ == '__main__':
    unittest.main()
