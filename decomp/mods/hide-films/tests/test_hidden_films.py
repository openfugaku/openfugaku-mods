"""Reviewer-run native regressions for runtime visibility and strict persistence."""
import json
from pathlib import Path
import struct
import sys
import unittest

from decomp.mods.lib.tests import card_film_fixture as cards
from decomp.mods.lib.tests import film_fixture as film
from decomp.mods.lib.films.native_records import identity


REFUSED = 2     # FM_FILMS_REFUSED


class HiddenFilms(cards.CardFixture, unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.release_build = film.modtest.shared('x70-release')
        cls.runtime_build = film.modtest.runtime('hide-films')
        film.gen.generate(film.DIRECTORY/'out/gen','x70-110')
        cls.provenance=json.loads((film.DIRECTORY/'out/gen/film-provenance.json').read_text())

    def setUp(self):
        self.addCleanup(film.RESULTS.clear)

    def fixture(self, build):
        f=film.Fixture(build)
        f.sym={s['name']:s for s in f.manifest['symbols']}
        cards.FILM_SIZE=(f.sym['film_users']['size']-8)//16
        return f

    def fixtures(self):
        for build in (self.release_build, self.runtime_build):
            yield self.fixture(build)

    def open_recipe(self, f):
        # EDIT/CHECK opens a resident catalog entry. Seed one parsed document
        # at the storage boundary so every later publication uses the same popup.
        documents = self.addr(f, 'recipes_documents')
        entry_size = f.sym['recipes_documents']['size'] // 9
        source = b'{"name":"A","film_simulation":"Provia"}'
        data = f.h.alloc(len(source) + 1, data=source + b'\0')
        self.assertEqual(f.call(self.addr(f, 'recipes_parse'), (documents, data, len(source), 0)), 0)
        # recipes.h: each entry ends in int valid and short index with ARM padding.
        self.poke(f, documents + entry_size - 8, struct.pack('<ih2x', 1, 0))
        # recipes_status.count follows busy, ready, result, generation and active.
        self.poke(f, self.addr(f, 'recipes_status') + 20, struct.pack('<I', 1))
        self.assertEqual(f.call(self.addr(f, 'recipes_edit_open'), (0,)), documents)

    def assert_recipes(self,f):
        count=f.call(self.addr(f,'film_catalog_count'))
        self.assertEqual(f.call(self.addr(f,'recipes_edit_count'),(0,)),count)
        for index in range(count):
            ident=f.call(self.addr(f,'film_catalog_id'),(index,))
            candidate=f.call(self.addr(f,'recipes_edit_candidate'),(0,index))
            self.assertEqual(f.h.read(candidate+156,64).split(b'\0')[0],
                             identity(f, self.addr(f, 'FM_Films_identity'), ident).encode())

    def decode(self, f, value):
        text = json.dumps(value).encode('ascii')
        buffer = f.h.alloc(len(text)+1)
        f.h.write(buffer, text+b'\0')
        return f.call(f.get(self.addr(f, 'film_visibility_settings') + 8), (buffer, len(text)))

    def encode(self, f):
        """The films section the actual writer produces."""
        out, writer = f.h.alloc(512), f.h.alloc(36)
        f.h.write(writer, struct.pack('<9i', out, 512, 0, 0, 0, 0, 0, 0, 0))
        self.assertEqual(f.call(f.get(self.addr(f, 'film_visibility_settings') + 12), (writer,)), 0)
        return json.loads(f.h.read(out, f.get(writer+8)))

    def keys(self, f):
        return [f.get(self.addr(f, 'film_children')+8*i)
                for i in range(f.call(self.addr(f, 'film_catalog_count')))]

    def ids(self, f):
        """Shown film IDs in picker order (card keys converted to their IDs)."""
        return [f.call(self.addr(f, 'film_catalog_id'), (i,))
                for i in range(f.call(self.addr(f, 'film_catalog_count')))]

    def check_default_toggles_and_last_shown_guard(self, f):
        # One row for each installed film, hidden or not, in picker order.
        self.assertEqual(self.decode(f, {'hidden': []}), 1)
        ids = self.ids(f)
        self.assertEqual(f.call(self.addr(f, 'HideFilms_count'), (0,)), len(ids))
        item = self.addr(f, 'HideFilms_item')
        for index, ident in enumerate(ids):
            self.assertEqual(f.call(item, (0, index)), ident + 1, index)
        for index in (0xffffffff, len(ids), 0x7fffffff):  # -1, one past the end, INT_MAX
            self.assertEqual(f.call(item, (0, index)), 0, index)

        self.open_recipe(f)
        self.assertEqual(self.decode(f, {}), 1)
        hidden = {7,9,8,10,5}
        self.assertFalse(hidden & set(self.keys(f)))
        for row in self.provenance['picker_order']:
            value = row['enum']
            key = value
            for hide in (0,1,0):
                self.assertEqual(f.call(self.addr(f,'FM_Films_hide'),(value,hide)),0,
                                 (row['slug'], value, hide))
                self.assertEqual(key in self.keys(f), not hide)
                self.assert_recipes(f)
        # The built-in card films (card-films) are shown too: hide by ID.
        for value in self.ids(f)[1:]:
            self.assertEqual(f.call(self.addr(f,'FM_Films_hide'),(value,1)),0)
        last, = self.ids(f)
        self.assertEqual(f.call(self.addr(f,'FM_Films_hide'),(last,1)),REFUSED)
        self.assertEqual(self.keys(f),[last])
        # The mode-specific count consumes the same runtime publication.
        self.assertEqual(f.call(0x9118fc,(0x1d,0x19a)),1)

    def test_release_defaults_toggle_every_film_and_last_shown_guard(self):
        self.check_default_toggles_and_last_shown_guard(self.fixture(self.release_build))

    def test_runtime_defaults_toggle_every_film_and_last_shown_guard(self):
        self.check_default_toggles_and_last_shown_guard(self.fixture(self.runtime_build))

    def test_full_card_recipe_list_tracks_runtime_visibility(self):
        for f in self.fixtures():
            self.open_recipe(f)
            for slot in range(16):
                ident=200+slot
                self.assertEqual(self.load(f,slot,ident,f'{ident}.JSN',
                    json.dumps({'name':f'Card {ident}'}))[0],0)
            self.publish(f,16)
            self.assertEqual(self.decode(f,{}),1)
            self.assertEqual(len(self.keys(f)),32)
            self.assert_recipes(f)
            for ident in (3,200,208,215):
                self.assertEqual(f.call(self.addr(f,'FM_Films_hide'),(ident,1)),0)
                self.assert_recipes(f)
                self.assertEqual(f.call(self.addr(f,'FM_Films_hide'),(ident,0)),0)
                self.assert_recipes(f)

    def test_invalid_documents_are_atomic_and_missing_cards_retained(self):
        for f in self.fixtures():
            self.assertEqual(self.decode(f, {'hidden':[3,200,215]}),1)
            self.assertNotIn(3,self.keys(f))
            before=self.keys(f)
            for value in ({'hidden':[3,3]},
                          {'hidden':[True]}, {'hidden':'all'}, {'unknown':[]}):
                self.assertEqual(self.decode(f,value),0xffffffea,value)
                self.assertEqual(self.keys(f),before)
            self.assertEqual(f.call(self.addr(f,'film_hidden'),(215,)),1)
            self.assertEqual(self.encode(f),{'hidden':[3,200,215]})
            # Films this build lacks (2 and 216) stay stored; the others apply.
            self.assertEqual(self.decode(f, {'hidden':[2,3,216]}),1)
            self.assertNotIn(3,self.keys(f))
            self.assertEqual(self.encode(f),{'hidden':[2,3,216]})
            self.assertEqual(self.decode(f, {}),1)
            self.assertEqual(self.encode(f),{})
            self.assertEqual(self.decode(f, {'hidden':[]}),1)
            self.assertEqual(self.encode(f),{'hidden':[]})
            self.assertIn(3,self.keys(f))
            self.check_suspended_visibility(f)

    def check_suspended_visibility(self, f):
        acros = self.consts()['FILM_ACROS_FIRST']
        suspend = self.addr(f, 'FM_Films_suspendHiding')
        effective = self.addr(f, 'FM_Films_developed')
        generation = self.addr(f, 'film_users') + 4  # follows the loaded count
        self.assertEqual(self.decode(f, {'hidden': [7]}), 1)
        self.assertEqual(f.call(effective, (7,)), acros)
        f.call(suspend, (1,))
        shown = self.keys(f)
        self.assertIn(7, shown)
        self.assertIn(9, shown)
        self.assertEqual(f.call(effective, (7,)), 7)
        self.assertEqual(self.encode(f), {'hidden': [7]})

        # 215 is an absent SD card film and 216 is unknown to this build.
        saved = {'hidden': [9, 215, 216]}
        before = f.get(generation)
        self.assertEqual(self.decode(f, saved), 1)
        self.assertEqual(f.get(generation), before)
        self.assertEqual(self.encode(f), saved)
        self.assertEqual(self.decode(f, {'hidden': [3, 3]}), 0xffffffea)
        self.assertEqual(f.get(generation), before)
        self.assertEqual(self.encode(f), saved)
        self.assertEqual(self.keys(f), shown)
        self.assertEqual(f.call(effective, (9,)), 9)

        f.call(suspend, (0,))
        self.assertEqual(self.keys(f), [key for key in shown if key != 9])
        self.assertEqual(f.call(effective, (9,)), acros + 1)
        self.assertEqual(f.call(effective, (7,)), 7)
        self.assertEqual(self.encode(f), saved)

    def test_hidden_monochrome_maps_to_matching_native_acros_while_enabled(self):
        for f in self.fixtures():
            self.assertEqual(self.decode(f, {}),1)
            monochrome = (7,9,8,10)
            acros_first = self.consts()['FILM_ACROS_FIRST']
            effective = self.addr(f, 'FM_Films_developed')
            for slot in range(4):
                ident=208+slot
                self.assertEqual(self.load(f,slot,ident,f'{ident}.JSN',
                    json.dumps({'name':'ACROS','base':'monochrome','icon':'acros'}))[0],0)
            self.publish(f,4)
            for offset, mono in enumerate(monochrome):
                ident = acros_first + offset
                self.assertEqual(f.call(effective, (mono,)), ident)
                f.options(mono)
                self.assertEqual(f.get(f.dev+0x108),0)
                self.assertEqual(f.get(f.dev+0x114),ident)
                self.assertEqual(f.call(self.addr(f,'FM_Films_hide'),(mono,0)),0)
                self.assertEqual(f.call(effective, (mono,)), mono)
            self.assertEqual(f.call(effective, (5,)), 5)  # SEPIA has no ACROS equivalent.
            self.publish(f,0)
            self.assertEqual(self.decode(f, {}), 1)
            for offset, mono in enumerate(monochrome):
                self.assertEqual(f.call(effective, (mono,)), acros_first + offset)
            self.poke(f, self.addr(f, 'film_builtin_enabled'), struct.pack('<I', 0))
            f.call(self.addr(f, 'film_user_publish'))
            for mono in monochrome:
                self.assertEqual(f.call(effective, (mono,)), mono)

    def test_card_visibility_survives_reload_and_empty_catalog_fallback(self):
        for f in self.fixtures():
            self.open_recipe(f)
            self.load(f,0,200,'200.JSN','{"name":"Card"}')
            self.publish(f,1)
            all_static=[row['enum'] for row in self.provenance['picker_order']]
            # Leave just one card shown; it remains the only choice after decode.
            self.assertEqual(self.decode(f,{'hidden':all_static}),1)
            key=14+film.gen.PROFILE_COUNT
            self.assertEqual(self.keys(f),[key])
            self.assert_recipes(f)
            # The absent-card fallback never erases the saved hidden set.
            self.publish(f,0)
            self.assertEqual(self.keys(f),[0])
            self.assertEqual(f.call(self.addr(f,'film_hidden'),(0,)),1)
            self.publish(f,1)
            self.assertEqual(self.keys(f),[key])
            self.assertEqual(f.call(self.addr(f,'FM_Films_hide'),(200,1)),REFUSED)
