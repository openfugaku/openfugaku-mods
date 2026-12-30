"""EDIT/CHECK writes one choice into a custom-setting file.

The live settings, CURRENT included, are never touched. The choice popup
reads recipes_edit_open/count/candidate/current; the write goes through
recipes_edit_value.
"""
import json
import unittest

from decomp.mods.recipes.tests import test_storage as storage


# recipes.h enum recipes_key.
FILM, DR, WB, KELVIN, RED, BLUE, HIGHLIGHT, SHADOW, COLOR, SHARPNESS, NR, ISO = range(12)
AUTO = tuple(range(12, 21))
EDITABLE = (FILM, DR, WB, RED, BLUE, HIGHLIGHT, SHADOW, COLOR, SHARPNESS, NR, ISO) + AUTO
# lib/films picker order with film-sims and the built-in card-films LEICA X.
# hide-films defaults hide the four stock monochrome rows and Sepia.
FILMS = (
    'Provia', 'Velvia', 'Astia', 'Classic Chrome', 'Pro Neg. Hi', 'Pro Neg. Std',
    'Eterna', 'Eterna Bleach', 'Classic Negative', 'Nostalgic Negative', 'Reala Ace',
    '213LEICA.JSN', 'Neutral', 'Acros', 'Acros Yellow', 'Acros Red', 'Acros Green',
)
STOCK_TONES = (2, 1, 0, -1, -2)
HALF_STEPS = (1.5, 0.5, -0.5, -1.5, 2.5, 3, 3.5, 4)  # tone-steps/extensions.c
EXTENDED_COLOR = (4, 3, -3, -4)
VOCABULARY = {
    FILM: ('film_simulation', 'Provia', FILMS),
    HIGHLIGHT: ('highlight', 0, STOCK_TONES + HALF_STEPS),
    SHADOW: ('shadow', 0, STOCK_TONES + HALF_STEPS),
    COLOR: ('color', 0, STOCK_TONES + EXTENDED_COLOR),
}
CAPACITY = {
    DR: 4, WB: 40, RED: 19, BLUE: 19, SHARPNESS: 5, NR: 5, ISO: 23,
    **{key: len(values) for key, (_, _, values) in VOCABULARY.items()},
    **{key: (17, 5, 15)[(key - AUTO[0]) % 3] for key in AUTO},
}


class EditTests(unittest.TestCase):
    fixture = storage.RecipeStorageTests.fixture
    call = storage.RecipeStorageTests.call
    text = storage.RecipeStorageTests.text
    drain = storage.RecipeStorageTests.drain
    status = storage.RecipeStorageTests.status
    catalog = storage.RecipeStorageTests.catalog
    index = storage.RecipeStorageTests.index
    document = storage.RecipeStorageTests.document

    @classmethod
    def setUpClass(cls):
        storage.RecipeStorageTests.setUpClass.__func__(cls)

    def open(self, file='A.JSN'):
        index = self.index(file)
        self.assertTrue(self.call('recipes_edit_open', index))
        return index

    def live(self, setting):
        return self.call('ui_profile_setting_read', setting, 0, 0, 7)

    def test_choice_counts_match_the_declared_vocabulary(self):
        self.fixture(b'{"name":"A","film_simulation":"Classic Chrome"}')
        self.open()
        counts = {key: self.call('recipes_edit_count', key) for key in EDITABLE}
        self.assertEqual(counts, CAPACITY)
        output = self.f.h.alloc(4096)
        parsed = self.f.h.alloc(4096)

        def format_recipe(recipe):
            length = self.call('recipes_format', recipe, output, 4096)
            self.assertGreater(length, 0)
            return length, json.loads(self.f.h.read(output, length))

        for key, (field, default, values) in VOCABULARY.items():
            for index, value in enumerate(values):
                with self.subTest(field=field, index=index):
                    recipe = self.call('recipes_edit_candidate', key, index)
                    self.assertNotEqual(recipe, 0)
                    length, document = format_recipe(recipe)
                    self.assertEqual(document.get(field, default), value)
                    self.assertEqual(self.call('recipes_parse', parsed, output, length, 0), 0)
                    self.assertEqual(format_recipe(parsed)[1], document)
            self.assertEqual(self.call('recipes_edit_candidate', key, len(values)), 0)

    def test_kelvin_choices_follow_white_balance_presets(self):
        self.fixture(b'{"name":"A","film_simulation":"Classic Chrome"}')
        a = self.open()
        count = self.call('recipes_edit_count', WB)
        self.assertEqual(count, 40)
        self.assertEqual(self.call('recipes_edit_current', WB), 0)
        self.assertNotEqual(self.call('recipes_edit_candidate', WB, count - 1), 0)
        self.assertEqual(self.call('recipes_edit_value', a, WB, count - 1), 0)
        self.assertEqual(self.drain(), 0)
        saved = self.document()
        self.assertEqual((saved['white_balance']['mode'], saved['white_balance']['kelvin']), ('kelvin', 10000))

    def test_edit_value_writes_only_the_file(self):
        self.fixture(b'{"name":"A","author":"Me","film_simulation":"Classic Chrome","sharpness":0}')
        a = self.open()
        before = self.live(SHARPNESS)
        self.assertEqual(self.call('recipes_edit_current', SHARPNESS), 2)
        self.assertEqual(self.call('recipes_edit_value', a, SHARPNESS, 0), 0)  # +2
        self.assertEqual(self.drain(), 0)
        saved = self.document()
        self.assertEqual((saved['name'], saved['author'], saved['sharpness']), ('A', 'Me', 2))
        self.assertEqual(self.live(SHARPNESS), before)
        self.assertEqual(self.call('recipes_edit_current', SHARPNESS), 0)

    def test_edit_value_keeps_other_fields(self):
        self.fixture(b'{"name":"A","film_simulation":"Classic Chrome","white_balance":"daylight",'
                     b'"white_balance_red":2,"white_balance_blue":-3,"color":2}')
        a = self.open()
        self.assertEqual(self.call('recipes_edit_value', a, SHADOW, 0), 0)  # +2
        self.assertEqual(self.drain(), 0)
        saved = self.document()
        self.assertEqual(saved['white_balance'], {'mode': 'daylight', 'shift_red': 2, 'shift_blue': -3})
        self.assertEqual(saved['color'], 2)
        self.assertEqual(saved['shadow'], 2)

    def test_edit_value_refuses_protected_files(self):
        self.fixture(b'{"name":"A","film_simulation":"Velvia","protected":true}')
        a = self.index('A.JSN')
        self.assertEqual(self.call('recipes_edit_value', a, SHARPNESS, 0), -13)

    def test_failed_write_keeps_the_file_and_live_settings(self):
        self.fixture(b'{"name":"A","film_simulation":"Classic Chrome","sharpness":0}')
        a = self.open()
        before = self.document()
        before_live = self.live(SHARPNESS)
        # Persistent CRC errors where the save writes: the file's own sector.
        from decomp.mods.recipes.tests.card_sectors import first_file_sector
        sector = first_file_sector(self.s.card.medium(), '/FUJIMOD/CSETTING/A.JSN')
        self.s.inject_data_error('write', sector=sector, after_sectors=0, occurrences=1000)
        self.assertEqual(self.call('recipes_edit_value', a, SHARPNESS, 0), 0)
        self.assertLess(self.drain(), 0)
        self.assertEqual(self.document(), before)
        self.assertEqual(self.live(SHARPNESS), before_live)


if __name__ == '__main__':
    unittest.main()
