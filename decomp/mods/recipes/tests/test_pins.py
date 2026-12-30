"""Favorites mirror the stock C1..C7 slots."""
import struct
import unittest
from decomp.mods.recipes.tests import test_storage as storage


class PinTests(unittest.TestCase):
    fixture = storage.RecipeStorageTests.fixture
    call = storage.RecipeStorageTests.call
    text = storage.RecipeStorageTests.text
    drain = storage.RecipeStorageTests.drain
    status = storage.RecipeStorageTests.status
    catalog = storage.RecipeStorageTests.catalog
    mapping = storage.RecipeStorageTests.mapping
    index = storage.RecipeStorageTests.index
    slot = storage.RecipeStorageTests.slot
    slot_file = storage.RecipeStorageTests.slot_file

    @classmethod
    def setUpClass(cls):
        storage.RecipeStorageTests.setUpClass.__func__(cls)

    def stock(self, slot, setting):
        return self.call('ui_profile_setting_read', setting, 0, 0, slot - 1)

    def test_favorite_writes_the_stock_slot_and_an_occupied_slot_moves_to_library(self):
        # A previously saved recipe can carry zero for an unavailable live ISO.
        self.fixture(extra={'FUJIMOD/RECIPES/B.JSN': b'{"name":"B","film_simulation":"Astia","iso":0}'})
        a, b = self.index('A.JSN'), self.index('B.JSN')
        self.assertEqual(self.call('recipes_move_to', a, 1, 1), 0); self.assertEqual(self.drain(), 0)
        self.assertEqual(self.mapping()['c1'], 'A.JSN')
        self.assertEqual(self.stock(1, 0x19a), 3)  # Velvia
        # Opening the library entry starts a read. Confirm before that read finishes.
        self.assertEqual(self.call('recipes_request', b), 0)
        self.assertEqual(self.call('recipes_move_to', b, 1, 1), 0); self.assertEqual(self.drain(), 0)
        self.assertEqual(self.mapping()['c1'], 'B.JSN')
        self.assertEqual(self.stock(1, 0x19a), 1)  # Astia
        self.assertEqual(storage.RecipeStorageTests.place(self, a), 0)
        self.assertEqual(self.mapping()['current'], 'A.JSN')
        self.assertEqual(self.status()[4], 0)
        self.assertTrue(self.call('recipes_recipe', a))
        self.assertTrue(self.call('recipes_recipe', b))

    def test_update_refreshes_a_pinned_slot(self):
        self.fixture()
        self.assertEqual(self.call('recipes_move_to', 0, 1, 2), 0); self.assertEqual(self.drain(), 0)
        self.assertEqual(self.stock(2, 0x19a), 3)
        live = self.f.h.alloc(4096)
        self.assertGreaterEqual(self.call('recipes_capture', live, self.text('A'), 0), 0)
        self.f.h.write(live + 156, b'Astia' + bytes(64 - 5))  # struct recipe: film after name
        self.assertEqual(self.call('recipes_write', 0, live), 0); self.assertEqual(self.drain(), 0)
        self.assertEqual(self.stock(2, 0x19a), 1)

    def test_create_into_a_slot_writes_the_stock_slot(self):
        self.fixture()
        self.assertEqual(self.call('recipes_create', self.text('Pinned'), 0, 1), 0)
        self.assertEqual(self.drain(), 0)
        index = self.index('PINNE000.JSN')
        self.assertEqual(self.slot(index), 1)
        self.assertEqual(self.mapping()['current'], 'PINNE000.JSN')
        self.assertEqual(self.mapping()['c1'], 'PINNE000.JSN')
        self.assertTrue(self.call('recipes_recipe', index))
        self.assertEqual(self.stock(1, 0x19a), self.call('ui_profile_setting_read', 0x19a, 0, 0, 7))


if __name__ == '__main__':
    unittest.main()
