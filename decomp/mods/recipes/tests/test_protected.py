"""The schema's protected flag is the only write guard."""
import unittest
from decomp.mods.recipes.tests import test_storage as storage


class ProtectedTests(unittest.TestCase):
    fixture = storage.RecipeStorageTests.fixture
    call = storage.RecipeStorageTests.call
    text = storage.RecipeStorageTests.text
    drain = storage.RecipeStorageTests.drain
    status = storage.RecipeStorageTests.status
    catalog = storage.RecipeStorageTests.catalog
    index = storage.RecipeStorageTests.index
    place = storage.RecipeStorageTests.place
    slot = storage.RecipeStorageTests.slot
    mapping = storage.RecipeStorageTests.mapping

    @classmethod
    def setUpClass(cls):
        storage.RecipeStorageTests.setUpClass.__func__(cls)

    def test_protected_file_refuses_changes_but_moves_and_copies(self):
        self.fixture(b'{"name":"A","film_simulation":"Velvia","protected":true}')
        self.assertEqual(self.call('recipes_write', 0, self.call('recipes_recipe', 0)), -13)
        self.assertEqual(self.call('recipes_rename', 0, self.text('No')), -13)
        self.assertEqual(self.call('recipes_erase', 0), -13)
        self.assertEqual(self.call('recipes_move_to', 0, 1, 2), 0); self.assertEqual(self.drain(), 0)
        self.assertEqual((self.place(0), self.slot(0)), (1, 2))
        self.assertEqual(self.call('recipes_copy_to', 0, 0, 0), 0); self.assertEqual(self.drain(), 0)
        copy = next(i for i, entry in enumerate(self.catalog()) if entry['name'] == 'A REMIX')
        self.assertFalse(self.catalog()[copy]['protected'])

    CREDITED = (b'{"name":"A","author":"Ann","description":"Warm","source_url":"https://example.com/a",'
                b'"source_attribution":"Example","film_simulation":"Velvia","iso":800}')

    def credits(self, name):
        saved = storage.RecipeStorageTests.document(self, name)
        return {key: saved.get(key) for key in
                ('author', 'description', 'source_url', 'source_attribution', 'based_on', 'protected')}

    def test_protect_and_unprotect_keep_the_credits(self):
        self.fixture(self.CREDITED)
        before = self.credits('CSETTING/A.JSN')
        self.assertEqual(self.call('recipes_set_protected', 0, 1), 0); self.assertEqual(self.drain(), 0)
        self.assertEqual(self.credits('CSETTING/A.JSN'), {**before, 'protected': True})
        self.assertEqual(self.call('recipes_set_protected', 0, 0), 0); self.assertEqual(self.drain(), 0)
        self.assertFalse(self.credits('CSETTING/A.JSN')['protected'])
        self.assertEqual({**self.credits('CSETTING/A.JSN'), 'protected': None}, before)
        self.assertEqual((self.catalog()[0]['author'], self.catalog()[0]['original']), ('Ann', 1))

    def test_a_copy_keeps_the_credits_and_names_its_original(self):
        self.fixture(self.CREDITED.replace(b'"iso":800', b'"iso":800,"protected":true'))
        self.assertEqual(self.call('recipes_copy_to', 0, 0, 0), 0); self.assertEqual(self.drain(), 0)
        copy = next(e for e in self.catalog() if e['name'] == 'A REMIX')
        self.assertEqual(self.credits('CSETTING/' + copy['file']),
                         dict(author='Ann', description='Warm', source_url='https://example.com/a',
                              source_attribution='Example', based_on='A.JSN', protected=None))
        self.assertEqual((copy['author'], copy['original'], copy['protected']), ('Ann', 0, 0))
        # A copy of the copy still names the original.
        self.assertEqual(self.call('recipes_copy_to', self.index(copy['file']), 0, 0), 0); self.assertEqual(self.drain(), 0)
        second = next(e for e in self.catalog() if e['name'] == 'A REMIX' and e['file'] != copy['file'])
        self.assertEqual(self.credits('CSETTING/' + second['file'])['based_on'], 'A.JSN')

    def test_a_copy_of_an_uncredited_file_names_no_original(self):
        self.fixture(b'{"name":"A","author":"Me","film_simulation":"Velvia"}')
        self.assertEqual(self.call('recipes_copy_to', 0, 0, 0), 0); self.assertEqual(self.drain(), 0)
        copy = next(e for e in self.catalog() if e['name'] == 'A REMIX')
        self.assertEqual((self.credits('CSETTING/' + copy['file'])['author'],
                          self.credits('CSETTING/' + copy['file'])['based_on']), ('Me', None))

    def test_save_current_as_new_keeps_the_credits_of_current(self):
        self.fixture(self.CREDITED)
        self.assertEqual(self.call('recipes_create', self.text('Mine'), 0, 0), 0); self.assertEqual(self.drain(), 0)
        saved = storage.RecipeStorageTests.document(self, 'CSETTING/MINE000.JSN')
        self.assertEqual((saved['name'], saved['author'], saved['source_url'], saved['based_on']),
                         ('Mine', 'Ann', 'https://example.com/a', 'A.JSN'))
        self.assertEqual(self.catalog()[self.index('MINE000.JSN')]['original'], 0)

    OWNED = {'FUJIMOD/SETTINGS.JSN': b'{"recipes":{"c1":"A.JSN","current":"A.JSN","active":1},"owner":{"name":"Jake","url":"https://example.com/jake"}}'}

    def owned(self, source):
        self.fixture(source, extra=self.OWNED)
        self.assertEqual(self.call('x70_settings_start', self.symbols['FM_ownerSettings'], 300), 0)
        self.assertEqual(self.drain(), 0)

    def test_a_copy_is_a_remix_by_the_owner(self):
        self.owned(self.CREDITED)
        self.assertEqual(self.call('recipes_copy_to', 0, 0, 0), 0); self.assertEqual(self.drain(), 0)
        copy = next(e for e in self.catalog() if e['name'] == 'A REMIX')
        saved = storage.RecipeStorageTests.document(self, 'CSETTING/' + copy['file'])
        self.assertEqual((saved['name'], saved['author'], saved['remixed_by'], saved['remixed_by_url'],
                          saved['based_on']),
                         ('A REMIX', 'Ann', 'Jake', 'https://example.com/jake', 'A.JSN'))
        self.assertNotIn('author_url', saved)
        self.assertEqual((copy['author'], copy['original']), ('Ann', 0))
        # A remix of the remix keeps its name.
        self.assertEqual(self.call('recipes_copy_to', self.index(copy['file']), 0, 0), 0); self.assertEqual(self.drain(), 0)
        self.assertEqual(sorted(e['name'] for e in self.catalog() if e['name'].startswith('A')),
                         ['A', 'A REMIX', 'A REMIX'])

    def test_a_remix_of_a_credited_file_is_not_an_original_without_based_on(self):
        self.owned(b'{"name":"A","source_url":"https://example.com/a","remixed_by":"Zoe","film_simulation":"Velvia"}')
        self.assertEqual(self.catalog()[0]['original'], 0)

    def test_a_new_setting_has_the_owner_as_author(self):
        self.owned(b'{"name":"A","film_simulation":"Velvia"}')
        self.call('recipes_unselect')
        self.assertEqual(self.call('recipes_create', self.text('Fresh'), 0, 0), 0); self.assertEqual(self.drain(), 0)
        saved = storage.RecipeStorageTests.document(self, 'CSETTING/FRESH000.JSN')
        self.assertEqual((saved['author'], saved['author_url'], saved.get('remixed_by')),
                         ('Jake', 'https://example.com/jake', None))
        self.assertEqual(self.catalog()[self.index('FRESH000.JSN')]['author'], 'Jake')

    def test_save_current_as_new_is_a_remix_by_the_owner(self):
        self.owned(self.CREDITED)
        self.assertEqual(self.call('recipes_create', self.text('Mine'), 0, 0), 0); self.assertEqual(self.drain(), 0)
        saved = storage.RecipeStorageTests.document(self, 'CSETTING/MINE000.JSN')
        self.assertEqual((saved['author'], saved['remixed_by'], saved['based_on']), ('Ann', 'Jake', 'A.JSN'))

    def test_the_remix_name_fits_and_is_not_repeated(self):
        self.fixture()
        out = self.f.h.alloc(64)
        def remix(name):
            self.call('recipes_remix_name', out, self.text(name))
            return bytes(self.f.h.read(out, 64)).split(b'\0')[0].decode()
        self.assertEqual(remix('Kodachrome 64'), 'Kodachrome 64 REMIX')
        self.assertEqual(remix('Kodachrome 64 REMIX'), 'Kodachrome 64 REMIX')
        self.assertEqual(remix('x' * 63), 'x' * 57 + ' REMIX')

    def test_unprotect_allows_changes(self):
        self.fixture(b'{"name":"A","film_simulation":"Velvia","protected":true}')
        self.assertEqual(self.call('recipes_set_protected', 0, 0), 0); self.assertEqual(self.drain(), 0)
        self.assertFalse(self.catalog()[0]['protected'])
        self.assertEqual(self.call('recipes_rename', 0, self.text('Renamed')), 0); self.assertEqual(self.drain(), 0)
        self.assertEqual(self.catalog()[0]['name'], 'Renamed')

    def test_protected_file_cannot_be_erased_with_the_hidden_set(self):
        self.fixture(extra={'FUJIMOD/RECIPES/B.JSN': b'{"name":"B"}',
                            'FUJIMOD/SETTINGS.JSN': b'{"recipes":{},"recipe_marks":{"hidden":"B.JSN A.JSN"}}'})
        self.assertEqual(self.call('recipes_set_protected', 0, 1), 0); self.assertEqual(self.drain(), 0)
        self.assertEqual(self.call('recipes_erase_hidden'), 0); self.assertEqual(self.drain(), 0)
        self.assertNotIn('FUJIMOD/RECIPES/B.JSN', self.s.files())
        self.assertIn('FUJIMOD/CSETTING/A.JSN', self.s.files())


if __name__ == '__main__':
    unittest.main()
