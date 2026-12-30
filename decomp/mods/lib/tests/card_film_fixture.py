import json
import struct
from decomp.mods.lib.tests import film_fixture as film
FILM_SIZE, ID, RECIPE, ICONS, LINES, LINE_TEXT, NAME, FILE = 420, 0, 4, 120, 128, 132, 378, 406
ICON_LETTERS = FILE + 13 + 128
RECIPE_SIZE = 116
MEMCPY = 0x4352c                         # stock memcpy (kernel0 symbol table)


def text_words(text):
    return struct.pack(f'<{len(text)}H', *(0xe100 + ord(c) for c in text))


def description_words(text):
    """Description lines: plain Unicode, drawn in the stock help font."""
    return struct.pack(f'<{len(text)}H', *(ord(c) for c in text))


class CardFixture:
    @classmethod
    def setUpClass(cls):
        cls.builds = [film.modtest.shared('x70-release'), film.modtest.runtime('film-sims')]
        film.gen.generate(film.DIRECTORY/'out/gen', 'x70-110')
        cls.provenance = json.loads((film.DIRECTORY/'out/gen/film-provenance.json').read_text())


    def fixtures(self):
        global FILM_SIZE
        for build in self.builds:
            f = film.Fixture(build)
            f.sym = {s['name']: s for s in f.manifest['symbols']}
            FILM_SIZE=(f.sym['film_users']['size']-8)//16
            yield f


    def addr(self, f, name):
        return int(f.sym[name]['address'], 16)


    def poke(self, f, address, data):
        """Guest-side store (stock memcpy): the harness refuses host writes into the mod payload."""
        scratch = f.h.alloc(len(data))
        f.h.write(scratch, data)
        f.call(MEMCPY, (address, scratch, len(data)))


    def load(self, f, slot, ident, name, text):
        """Parse `text` with the mod's parser into film_users.films[slot]."""
        base = self.addr(f, 'film_users') + 8 + slot * FILM_SIZE
        header = bytearray(FILM_SIZE)
        struct.pack_into('<I', header, ID, ident)
        header[FILE:FILE+len(name)] = name.encode('ascii')
        self.poke(f, base, bytes(header))
        raw = text.encode('ascii')
        buffer = f.h.alloc(len(raw) + 1)
        f.h.write(buffer, raw + b'\0')
        result=f.h.call(self.addr(f,'FM_FilmDocument_parse'),(base,buffer,len(raw)),max_instructions=2000000,record_stores=True)
        self.assertIsNone(result['failure'],result);self.assertTrue(result['returned']);return result['return_value'],base


    def publish(self, f, count):
        self.poke(f, self.addr(f, 'film_users'), struct.pack('<I', count))
        f.call(self.addr(f, 'film_user_publish'))


    def recipe(self, f, base):
        return f.h.read(base + RECIPE, RECIPE_SIZE)


    def source(self, f, slug):
        index = [s['slug'] for s in self.provenance['sources']].index(slug)
        return f.h.read(self.addr(f, 'film_sources') + index * RECIPE_SIZE, RECIPE_SIZE)


    def consts(self):
        gen_h = (film.DIRECTORY/'out/gen/film_gen.h').read_text()
        return {l.split()[1]: int(l.split()[2].rstrip('u'), 0) for l in gen_h.splitlines()
                if l.startswith('#define FILM_') and len(l.split()) == 3}
