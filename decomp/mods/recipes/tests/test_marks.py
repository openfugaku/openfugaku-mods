"""Places and library views for custom settings v3.

C1..C7 are favorites, the hidden set is the second place, and LIBRARY is
everything else. The library views are BY NAME, ANY COLOR, ANY MONOCHROME,
USES CUSTOM FILM and MY RECIPES; BY FILM SIMULATION and BY AUTHOR are group lists.
"""
import json
import unittest
from decomp.mods.recipes.tests import test_storage as storage

OWN_A = b'{"name":"Own A","film_simulation":"Velvia"}'
OWN_B = b'{"name":"Own B","film_simulation":"Astia"}'
OWN_P = b'{"name":"Own P","film_simulation":"Provia"}'
MONO = b'{"name":"Mono","film_simulation":"Monochrome"}'
ETERNA = b'{"name":"Eterna","film_simulation":"Eterna"}'


class MarkTests(unittest.TestCase):
    fixture = storage.RecipeStorageTests.fixture
    call = storage.RecipeStorageTests.call
    text = storage.RecipeStorageTests.text
    drain = storage.RecipeStorageTests.drain
    status = storage.RecipeStorageTests.status
    restart = storage.RecipeStorageTests.restart
    remove = storage.RecipeStorageTests.remove
    insert = storage.RecipeStorageTests.insert
    catalog = storage.RecipeStorageTests.catalog
    index = storage.RecipeStorageTests.index
    place = storage.RecipeStorageTests.place
    slot = storage.RecipeStorageTests.slot
    slot_file = storage.RecipeStorageTests.slot_file
    marks = storage.RecipeStorageTests.marks

    @classmethod
    def setUpClass(cls):
        storage.RecipeStorageTests.setUpClass.__func__(cls)

    def card(self, settings=None, files=None):
        settings = dict(settings or {'recipes': {}})
        if isinstance(settings.get('recipe_marks'), dict):
            settings['recipe_marks'] = {k: ' '.join(v) if isinstance(v, list) else v
                                        for k, v in settings['recipe_marks'].items()}
        extra = {'FUJIMOD/RECIPES/B.JSN': OWN_B,
                 'FUJIMOD/RECIPES/P.JSN': OWN_P,
                 'FUJIMOD/SETTINGS.JSN': json.dumps(settings).encode()}
        extra.update(files or {})
        self.fixture(OWN_A, extra=extra)

    def view(self, view):
        return [self.catalog()[self.call('recipes_view_member', view, i)]['name']
                for i in range(self.call('recipes_view_count', view))]

    def film_groups(self):
        result = []
        for group in range(self.call('recipes_film_group_count')):
            out = self.f.h.alloc(12)
            self.assertEqual(self.call('recipes_film_group', group, out, out + 4, out + 8), 0)
            film, first, count = (int.from_bytes(self.f.h.read(out + 4 * i, 4), 'little', signed=True)
                                  for i in range(3))
            result.append((film, [self.catalog()[self.call('recipes_film_group_member', first + i)]['name']
                                  for i in range(count)]))
        return result

    def test_library_views_sort_by_name_and_exclude_favorites_and_hidden(self):
        self.card({'recipes': {'c1': 'A.JSN'}, 'recipe_marks': {'hidden': ['M.JSN']}},
                  {'FUJIMOD/RECIPES/M.JSN': MONO, 'FUJIMOD/RECIPES/E.JSN': ETERNA})
        self.assertEqual(self.view(0), ['Eterna', 'Own B', 'Own P'])
        self.assertEqual(self.view(1), ['Eterna', 'Own B', 'Own P'])
        self.assertEqual(self.view(2), [])
        self.assertEqual(self.view(3), ['Eterna'])
        self.assertEqual(self.place(self.index('M.JSN')), 2)
        self.assertEqual(self.place(self.index('A.JSN')), 1)

    def test_film_groups_do_not_duplicate_and_follow_picker_order(self):
        self.card({'recipes': {'c1': 'A.JSN'}}, {'FUJIMOD/RECIPES/M.JSN': MONO, 'FUJIMOD/RECIPES/E.JSN': ETERNA})
        groups = self.film_groups()
        self.assertEqual([members for _, members in groups], [['Eterna'], ['Own P'], ['Own B'], ['Mono']])
        films = [film for film, _ in groups]
        self.assertEqual(len(films), len(set(films)))
        self.assertEqual([m for _, members in groups for m in members],
                         ['Eterna', 'Own P', 'Own B', 'Mono'])

    def author_groups(self):
        result = []
        for group in range(self.call('recipes_author_group_count')):
            out = self.f.h.alloc(12)
            self.assertEqual(self.call('recipes_author_group', group, out, out + 4, out + 8), 0)
            author, first, count = (int.from_bytes(self.f.h.read(out + 4 * i, 4), 'little') for i in range(3))
            name = bytes(self.f.h.read(self.call('recipes_author_name', author), 64)).split(b'\0')[0].decode()
            result.append((name, [self.catalog()[self.call('recipes_author_group_member', first + i)]['name']
                                  for i in range(count)]))
        return result

    def test_author_groups_sort_by_author_with_no_author_last(self):
        def setting(name, author=None):
            return json.dumps({'name': name, **({'author': author} if author else {})}).encode()
        self.card({'recipes': {'c1': 'A.JSN'}, 'recipe_marks': {'hidden': ['H.JSN']}},
                  {'FUJIMOD/RECIPES/B.JSN': setting('Own B', 'zoe'),
                   'FUJIMOD/RECIPES/P.JSN': setting('Own P', 'Adam'),
                   'FUJIMOD/RECIPES/Q.JSN': setting('Another', 'zoe'),
                   'FUJIMOD/RECIPES/L.JSN': setting('Long', 'x' * 64),
                   'FUJIMOD/RECIPES/N.JSN': setting('Numbered', 7),
                   'FUJIMOD/RECIPES/H.JSN': setting('Hidden', 'Hider')})
        self.assertEqual(self.author_groups(), [('Adam', ['Own P']), ('zoe', ['Another', 'Own B']),
                                                ('', ['Long', 'Numbered'])])
        self.assertEqual(self.catalog()[self.index('H.JSN')]['author'], 'Hider')

    def test_a_rewritten_file_keeps_its_author_and_an_erased_author_leaves_the_groups(self):
        self.card({'recipes': {}}, {'FUJIMOD/RECIPES/B.JSN': b'{"name":"Own B","author":"Zoe","film_simulation":"Astia"}'})
        b = self.index('B.JSN')
        self.assertEqual(self.call('recipes_rename', b, self.text('Renamed')), 0); self.assertEqual(self.drain(), 0)
        self.assertEqual(self.author_groups(), [('Zoe', ['Renamed']), ('', ['Own A', 'Own P'])])
        self.assertEqual(self.call('recipes_erase', self.index('B.JSN')), 0); self.assertEqual(self.drain(), 0)
        self.assertEqual(self.author_groups(), [('', ['Own A', 'Own P'])])

    def test_my_recipes_lists_everything_but_credited_originals(self):
        self.card({'recipes': {}}, {
            'FUJIMOD/RECIPES/B.JSN': b'{"name":"Own B","source_url":"https://example.com/b"}',
            'FUJIMOD/RECIPES/P.JSN': b'{"name":"Own P","source_url":"https://example.com/b","based_on":"B.JSN"}'})
        self.assertEqual(self.view(0), ['Own A', 'Own B', 'Own P'])
        self.assertEqual(self.view(4), ['Own A', 'Own P'])

    def test_favorite_and_hidden_places_are_exclusive(self):
        self.card()
        b = self.index('B.JSN')
        self.assertEqual(self.call('recipes_move_to', b, 2, 0), 0); self.assertEqual(self.drain(), 0)
        self.assertEqual(self.place(b), 2)
        self.assertEqual(self.call('recipes_move_to', b, 1, 2), 0); self.assertEqual(self.drain(), 0)
        self.assertEqual((self.place(b), self.slot(b)), (1, 2))
        self.assertNotIn('B.JSN', self.marks().get('hidden', ''))
        self.assertEqual(self.call('recipes_move_to', b, 0, 0), 0); self.assertEqual(self.drain(), 0)
        self.assertEqual(self.place(b), 0)

    def test_one_file_is_in_at_most_one_slot(self):
        # The duplicate is read from an SD card whose stock profiles were
        # already imported. First-use import can populate an empty slot.
        self.card({'recipes': {'c1': 'A.JSN', 'c2': 'A.JSN', 'stock_imported': True}})
        self.assertEqual(self.slot(self.index('A.JSN')), 1)
        self.assertEqual(self.slot_file(2), -1)

    def test_hidden_set_persists_and_a_pin_clears_it(self):
        self.card()
        b = self.index('B.JSN')
        self.assertEqual(self.call('recipes_move_to', b, 2, 0), 0); self.assertEqual(self.drain(), 0)
        self.restart()
        self.assertEqual(self.place(self.index('B.JSN')), 2)
        b = self.index('B.JSN')
        self.assertEqual(self.call('recipes_move_to', b, 1, 3), 0); self.assertEqual(self.drain(), 0)
        self.assertEqual(self.place(b), 1)
        self.assertEqual(self.marks().get('hidden', ''), '')

    def test_old_favorites_and_order_are_ignored(self):
        self.card({'recipes': {}, 'recipe_marks': {'favorites': 'B.JSN', 'order': 'P.JSN B.JSN', 'hidden': 'P.JSN'}})
        self.assertEqual(self.place(self.index('B.JSN')), 0)
        self.assertEqual(self.place(self.index('P.JSN')), 2)
        self.assertEqual(self.view(0), ['Own A', 'Own B'])

    def test_hidden_list_over_the_limit_is_refused(self):
        # Distinct prefixes let the native duplicate scan reach the entry limit
        # within the mounted-storage fixture's normal instruction budget.
        names = ' '.join(f'{i:02X}MARK.JSN' for i in range(256))
        self.card({'recipes': {}, 'recipe_marks': {'hidden': names}})
        self.assertTrue(self.f.get(self.symbols['recipes_marks_refusals']) & 1)
        self.assertFalse(self.call('recipes_is_hidden', 0))

    def test_card_swap_uses_the_new_cards_places(self):
        self.card({'recipes': {}, 'recipe_marks': {'hidden': 'B.JSN'}})
        self.assertEqual(self.place(self.index('B.JSN')), 2)
        self.remove()
        self.s.replace_files({'FUJIMOD/CSETTING/B.JSN': OWN_B,
                              'FUJIMOD/SETTINGS.JSN': b'{"recipes":{},"recipe_marks":{"hidden":"A.JSN"}}'})
        self.insert()
        self.assertEqual(self.place(self.index('B.JSN')), 0)

    def test_erase_hidden_skips_protected(self):
        self.card({'recipes': {}, 'recipe_marks': {'hidden': 'B.JSN P.JSN'}},
                  {'FUJIMOD/RECIPES/P.JSN': b'{"name":"Own P","protected":true}'})
        self.assertEqual(self.call('recipes_erase_hidden'), 0); self.assertEqual(self.drain(), 0)
        self.assertNotIn('FUJIMOD/RECIPES/B.JSN', self.s.files())
        self.assertIn('FUJIMOD/RECIPES/P.JSN', self.s.files())


if __name__ == '__main__':
    unittest.main()
