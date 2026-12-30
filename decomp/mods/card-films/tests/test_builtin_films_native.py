"""Built-in card films (LEICA X): compiled definitions, boot publication with
no card, and deduplication against old card files. Files numbered 208-211 are
ordinary card films.

Uses the film fixture (film-sims, card-films, film-editor) whose early inits
register the built-ins exactly as boot does; no camera.
"""
import json
from pathlib import Path
import struct
import unittest

from decomp.mods.lib.tests import card_film_fixture as cards
from decomp.mods.lib.tests.card_film_fixture import CardFixture, NAME, FILE
from decomp.mods.lib.films.native_records import identity

BUILTIN = Path(__file__).resolve().parents[1] / 'builtin'
FILES = [BUILTIN / 'leica-x/FUJIMOD/FILMS/213LEICA.JSN']
IDS = [213]
NAMES = ['LEICA X']
ACROS = [20, 21, 22, 23]     # the film-sims ACROS films (Neutral is 19)
# lib/films/files struct FM_FilmFilesState.
LOADER_STATE, LOADER_RELOAD, LOADER_TAKEN, LOADER_EPOCH = 0, 48, 68, 72
DONE = 4


class BuiltinFilms(CardFixture, unittest.TestCase):
    def users(self, f):
        return self.addr(f, 'film_users')

    def slot(self, f, base, index):
        return base + index * cards.FILM_SIZE

    def entries(self, f):
        base = self.users(f)
        count = f.get(base)
        return [dict(id=f.get(self.slot(f, base + 8, i)),
                     builtin=f.get(self.slot(f, base + 8, i) + cards.FILM_SIZE - 4),
                     name=f.h.read(self.slot(f, base + 8, i) + NAME, 28).split(b'\0')[0].decode(),
                     file=f.h.read(self.slot(f, base + 8, i) + FILE, 13).split(b'\0')[0].decode(),
                     recipe=f.h.read(self.slot(f, base + 8, i) + 4, 116))
                for i in range(count)]

    def merge(self, f, count):
        self.poke(f, self.users(f), struct.pack('<I', 0))
        return f.call(self.addr(f, 'FM_FilmRecords_mergeBuiltIns'), (count,))

    def test_definitions_are_the_shipped_documents(self):
        self.assertEqual([path.name for path in FILES], ['213LEICA.JSN'])
        self.assertEqual([json.loads(path.read_text())['name'] for path in FILES], NAMES)
        for f in self.fixtures():
            builtins = self.addr(f, 'FM_filmBuiltIns')
            self.assertEqual(f.get(builtins), 1)
            # FM_FILM_BUILT_INS (lib/film-storage)
            self.assertEqual(f.sym['FM_filmBuiltIns']['size'], 4 + 2 * cards.FILM_SIZE)
            for index, (ident, path) in enumerate(zip(IDS, FILES)):
                with self.subTest(build=f.build, id=ident):
                    base = builtins + 4 + index * cards.FILM_SIZE
                    self.assertEqual(f.get(base), ident)
                    self.assertEqual(f.get(base + cards.FILM_SIZE - 4), 1)
                    self.assertEqual(f.h.read(base + FILE, 13).split(b'\0')[0].decode(), path.name)
                    # The compiled film is what the card loader parses from the file.
                    status, parsed = self.load(f, 15, ident, path.name, path.read_text())
                    self.assertEqual(status, 0)
                    self.assertEqual(f.h.read(base + 4, cards.FILM_SIZE - 8),
                                     f.h.read(parsed + 4, cards.FILM_SIZE - 8))

    def test_published_at_boot_with_no_card(self):
        for f in self.fixtures():
            entries = self.entries(f)
            self.assertEqual([e['id'] for e in entries], IDS)
            self.assertEqual([e['name'] for e in entries], NAMES)
            self.assertTrue(all(e['builtin'] for e in entries))
            ids = [f.call(self.addr(f, 'film_catalog_id'), (i,))
                   for i in range(f.call(self.addr(f, 'film_catalog_count')))]
            for ident in IDS + ACROS:
                self.assertEqual(ids.count(ident), 1, ident)
            # LEICA X keeps its after-color position: before Neutral (19).
            self.assertLess(ids.index(213), ids.index(19))
            self.assertEqual(f.call(self.addr(f, 'film_installed'), (213,)), 1)

    def test_identical_old_files_are_ignored_and_changed_ones_override(self):
        for f in self.fixtures():
            leica = json.loads(FILES[0].read_text())
            leica.update(name='LEICA X MINE', chroma=[1100, 0, 0, 1100])
            self.assertEqual(self.load(f, 0, 200, '200DESRT.JSN', '{"name":"Desert"}')[0], 0)
            self.assertEqual(self.load(f, 1, 208, '208MINE.JSN', '{"name":"Mine"}')[0], 0)
            self.assertEqual(self.load(f, 2, 213, '213LEICA.JSN', json.dumps(leica))[0], 0)
            count = self.merge(f, 3)
            self.assertEqual(count, 3)
            self.publish(f, count)
            entries = self.entries(f)
            self.assertEqual([e['id'] for e in entries], [200, 208, 213])
            self.assertEqual([e['builtin'] for e in entries], [0, 0, 0])
            self.assertEqual(entries[1]['name'], 'Mine')
            self.assertEqual(entries[2]['name'], 'LEICA X MINE')
            self.assertEqual(entries[2]['file'], '213LEICA.JSN')
            ids = [f.call(self.addr(f, 'film_catalog_id'), (i,))
                   for i in range(f.call(self.addr(f, 'film_catalog_count')))]
            for ident in [200, 208, 213] + ACROS:
                self.assertEqual(ids.count(ident), 1, ident)

            def lookup(text):
                address = f.h.alloc(len(text) + 1, data=text + b'\0')
                return f.call(self.addr(f, 'FM_Films_lookup'), (address,))

            def check_name(ident, expected):
                self.assertEqual(identity(f, self.addr(f, 'FM_Films_identity'), ident), expected.decode())

            def check_alias():
                self.assertEqual(lookup(b'CLASSIC-NEGATIVE-X70'), 15)
                check_name(15, b'Classic Negative')

            def check_loaded():
                check_alias()
                self.assertEqual(lookup(b'213LEICA.JSN'), 213)
                self.assertEqual(lookup(b'213leica.jsn'), 213)
                check_name(213, b'213LEICA.JSN')
                self.assertEqual(lookup(b'LEICA X MINE'), 0xffffffff)

            check_loaded()
            # Keep the old slot bytes in place to catch stale filename lookups.
            self.publish(f, 0)
            self.assertEqual(lookup(b'213LEICA.JSN'), 0xffffffff)
            self.assertIsNone(identity(f, self.addr(f, 'FM_Films_identity'), 213))
            check_alias()
            self.publish(f, count)
            check_loaded()

    def test_icon_alone_is_not_film_data(self):
        # Same film data, another icon (the 20261106 card's LEICA X says
        # classic-chrome, the built-in leica-x): identical, the built-in stays.
        # Same icon, other film data: the card file overrides.
        for f in self.fixtures():
            leica = json.loads(FILES[0].read_text())
            self.assertEqual(leica['icon'], 'leica-x')
            other_icon = dict(leica, icon='classic-chrome')
            other_data = dict(leica, chroma=[1100, 0, 0, 1100])
            for document, builtin in ((other_icon, 2), (other_data, 0)):
                with self.subTest(build=f.build, icon=document['icon'], chroma=document['chroma']):
                    self.assertEqual(self.load(f, 0, 213, '213LEICA.JSN', json.dumps(document))[0], 0)
                    count = self.merge(f, 1)
                    self.poke(f, self.users(f), struct.pack('<I', count))
                    entry = next(e for e in self.entries(f) if e['id'] == 213)
                    self.assertEqual(entry['builtin'], builtin)
                    self.assertEqual(entry['file'], '213LEICA.JSN')

    def test_old_card_files_with_other_captions_are_ignored(self):
        # The 20261106 card's optional LEICA X file, verbatim, and the same film
        # with a reworded description: both are the built-in, not overrides.
        old = Path(__file__).resolve().parent / 'fixtures/card-20261106'
        files = sorted(old.glob('*.JSN'))
        self.assertEqual([path.name for path in files], [path.name for path in FILES])
        for f in self.fixtures():
            builtins = self.addr(f, 'FM_filmBuiltIns')
            for slot, (path, ident) in enumerate(zip(files, IDS)):
                document = json.loads(path.read_text())
                if slot % 2:
                    document['description'] = 'A reworded caption\nover two lines'
                self.assertEqual(self.load(f, slot, ident, path.name, json.dumps(document))[0], 0)
            self.assertEqual(self.merge(f, 1), 1)
            self.poke(f, self.users(f), struct.pack('<I', 1))
            entries = self.entries(f)
            self.assertEqual([e['id'] for e in entries], IDS)
            self.assertEqual([e['builtin'] for e in entries], [2])
            for index, entry in enumerate(entries):
                # The built-in's own film, caption included, is published.
                base = builtins + 4 + index * cards.FILM_SIZE
                slot = self.slot(f, self.users(f) + 8, index)
                self.assertEqual(f.h.read(slot + 4, cards.FILM_SIZE - 8), f.h.read(base + 4, cards.FILM_SIZE - 8))

    def test_a_full_card_keeps_all_sixteen_numbers(self):
        for f in self.fixtures():
            for slot, ident in enumerate(range(200, 216)):
                self.assertEqual(self.load(f, slot, ident, f'{ident}.JSN', '{"name":"Card %d"}' % ident)[0], 0)
            self.assertEqual(self.merge(f, 16), 16)
            self.poke(f, self.users(f), struct.pack('<I', 16))
            entries = self.entries(f)
            self.assertEqual([e['id'] for e in entries], list(range(200, 216)))
            self.assertFalse(any(e['builtin'] for e in entries))
            # Fifteen owner films plus the built-in also fit.
            for slot, ident in enumerate(i for i in range(200, 216) if i not in IDS):
                self.load(f, slot, ident, f'{ident}.JSN', '{"name":"Card %d"}' % ident)
            self.assertEqual(self.merge(f, 15), 16)
            self.poke(f, self.users(f), struct.pack('<I', 16))
            self.assertEqual([e['id'] for e in self.entries(f)], list(range(200, 216)))

    def test_new_film_numbers_fall_back_to_a_builtin_number(self):
        for f in self.fixtures():
            self.assertEqual(f.sym['FM_filmFiles']['size'], LOADER_EPOCH + 4)
            loader = self.addr(f, 'FM_filmFiles')
            epoch = f.call(self.addr(f, 'FM_Cardio_mediaEpoch'))
            self.poke(f, loader + LOADER_STATE, struct.pack('<I', DONE))
            self.poke(f, loader + LOADER_RELOAD, struct.pack('<I', 0))
            self.poke(f, loader + LOADER_EPOCH, struct.pack('<I', epoch))
            owner = [i for i in range(200, 216) if i not in IDS]

            def free_id():
                self.assertEqual(f.call(self.addr(f, 'FM_FilmFiles_ready')), 1)
                value = f.call(self.addr(f, 'FM_FilmFiles_newId'))
                return struct.unpack('<i', struct.pack('<I', value))[0]

            # Fourteen owner films: the remaining ordinary number comes first.
            for slot, ident in enumerate(owner[:14]):
                self.load(f, slot, ident, f'{ident}.JSN', '{}')
            self.poke(f, self.users(f), struct.pack('<I', self.merge(f, 14)))
            self.poke(f, loader + LOADER_TAKEN, struct.pack('<I', sum(1 << (i - 200) for i in owner[:14])))
            self.assertEqual(free_id(), owner[14])
            # Fifteen: the built-in's number, which no card file uses.
            for slot, ident in enumerate(owner):
                self.load(f, slot, ident, f'{ident}.JSN', '{}')
            self.poke(f, self.users(f), struct.pack('<I', self.merge(f, 15)))
            taken = sum(1 << (i - 200) for i in owner)
            self.poke(f, loader + LOADER_TAKEN, struct.pack('<I', taken))
            self.assertEqual(free_id(), 213)
            # 213 used by an unreadable file: the built-in stays, no number is left.
            self.poke(f, loader + LOADER_TAKEN, struct.pack('<I', taken | 1 << 13))
            self.assertEqual(free_id(), -1)


if __name__ == '__main__':
    unittest.main()
