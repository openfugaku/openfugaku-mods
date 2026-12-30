#!/usr/bin/env python3
"""Card-loaded films (lib/film-storage document.c, film_user.c), strict Rust DriverHarness; no camera.

Uses the film-sims fixture of test_film_sims.py with the built image and
runtime manifests. Films are parsed by the mod's own parser from text placed
in harness memory, published by film_user_publish, then checked through the
stock picker traversal, text lookup and processing builders.
"""
import importlib.util
import json
import struct
import unittest

from decomp.mods.lib.tests import film_fixture as film
from decomp.mods.lib.tests import card_film_fixture as cards
from decomp.mods.lib.tests.card_film_fixture import *

class CardFilms(cards.CardFixture, unittest.TestCase):








    def picker_order(self):
        """Static picker rows (stock and built-in films) in generate.py PICKER_ORDER."""
        return [row['enum'] for row in self.provenance['picker_order']]

    def test_file_names_to_ids(self):
        for f in self.fixtures():
            for name, expected in [('200BARNG.JSN', 200), ('215.JSN', 215), ('200barng.jsn', 200),
                                   ('216A.JSN', -1), ('199A.JSN', -1), ('20A.JSN', -1),
                                   ('200BARNG.JPG', -1), ('200ABCDEF.JSN', -1), ('X200.JSN', -1)]:
                buffer = f.h.alloc(16)
                f.h.write(buffer, name.encode('ascii') + b'\0')
                result = struct.unpack('<i', struct.pack('<I', f.call(self.addr(f, 'FM_FilmDocument_id'), (buffer,))))[0]
                with self.subTest(build=f.build, name=name):
                    self.assertEqual(result, expected)

    def test_parse_base_overrides_and_defaults(self):
        for f in self.fixtures():
            status, base = self.load(f, 0, 203, '203BAR.JSN', json.dumps({'name':'Bar Neg','base':'classic-neg','icon':'classic-chrome','description':'Lifted shadows\nfor dim bars','matrix':[1000,24,0,0,1024,0,0,0,1024]}))
            self.assertEqual(status, 0)
            recipe = self.recipe(f, base)
            expected = bytearray(self.source(f, 'classic-neg'))
            struct.pack_into('<9h', expected, 0, 1000, 24, 0, 0, 1024, 0, 0, 0, 1024)
            self.assertEqual(recipe, bytes(expected))
            chrome = [s['slug'] for s in self.provenance['sources']].index('classic-chrome')
            self.assertEqual(f.h.read(base + ICONS, 8),
                             f.h.read(self.addr(f, 'film_icon_names') + 12*chrome + 4, 8))
            self.assertEqual(f.h.read(base + NAME, 8), b'Bar Neg\0')
            self.assertEqual(f.get(base + LINES), 2)
            self.assertEqual(f.h.read(base + LINE_TEXT, 30), description_words('Lifted shadows') + b'\0\0')
            # No name, no description, no base, no icon: PROVIA, generated name, custom icon.
            status, base = self.load(f, 1, 207, '207.JSN', '{"tone_curve":{"combined":{"widths":[2,2,3,4,5,5,5,6,6]}}}')
            self.assertEqual(status, 0)
            self.assertEqual(f.h.read(base + NAME, 7), b'Custom\0')
            self.assertEqual(self.recipe(f, base)[:26], self.source(f, 'provia')[:26])
            self.assertEqual(struct.unpack('<II', f.h.read(base + ICONS, 8)),
                             tuple(i['resource'] for i in self.provenance['ui']['icons'] if i['profile'] == 'custom'))

    def test_description_wraps_at_words_within_the_panel(self):
        """Lines break at spaces within 22 characters (the stock X70 line
        width); a newline forces a break; at most three lines."""
        cases = [('Warm tones with lifted shadows for dim bars and night streets',
                  ['Warm tones with lifted', 'shadows for dim bars', 'and night streets']),
                 ('Short\nlines kept', ['Short', 'lines kept']),
                 ('Averyveryverylongwordwithoutspaces here',
                  ['Averyveryverylongwordw', 'ithoutspaces here']),
                 ('one two three four five six seven eight nine ten eleven twelve thirteen',
                  ['one two three four', 'five six seven eight', 'nine ten eleven twelve'])]
        for f in self.fixtures():
            for text, expected in cases:
                status, base = self.load(f, 0, 204, '204WRAP.JSN', json.dumps({'name': 'Wrap', 'description': text}))
                self.assertEqual(status, 0)
                with self.subTest(build=f.build, text=text):
                    self.assertEqual(f.get(base + LINES), len(expected))
                    for line, words in enumerate(expected):
                        at = base + LINE_TEXT + line * 82
                        self.assertEqual(f.h.read(at, 2 * len(words) + 2), description_words(words) + b'\0\0')

    def test_parse_rejects_bad_values(self):
        bad=[{'matrix':[1,2,3]},{'matrix':list(range(10))},{'chroma':[5000,0,0,0]},
             {'luma':{'bounds':[10,5,20,30]}},{'tone_curve':{'combined':{'widths':[8,8,0,0,0,0,0,0,0]}}},
             {'base':'kodachrome'},{'icon':'nope'},{'icon':'text:'},{'icon':'text:ABCDE'},
             {'icon':'text:A1'},{'icon':'text:A B'},{'icon':'text:\u00e9'},
             {'name':'x'*28},{'unknown':1},
             {'preview':{'matrix':[1,2,3]}},{'preview':{'matrix':list(range(10))}},
             {'preview':{'matrix':[5000]+[0]*8}},{'preview':{'chroma':[0,0,0,0]}}]
        for f in self.fixtures():
            for value in bad:
                status,_=self.load(f,0,200,'200.JSN',json.dumps({'name':'ok',**value}))
                self.assertLess(struct.unpack('<i',struct.pack('<I',status))[0],0)

    def test_text_icons_preserve_case_and_use_custom_fallback(self):
        for f in self.fixtures():
            icons = tuple(i['resource'] for i in self.provenance['ui']['icons']
                          if i['profile'] == 'custom')
            for slot, value, letters in ((0, 'text:A', b'A'), (1, 'text:AbCd', b'AbCd')):
                status, base = self.load(f, slot, 200 + slot, f'{200 + slot}.JSN',
                                         json.dumps({'name': 'Text', 'icon': value}))
                self.assertEqual(status, 0)
                self.assertEqual(struct.unpack('<II', f.h.read(base + ICONS, 8)), icons)
                self.assertEqual(f.h.read(base + cards.ICON_LETTERS, 5),
                                 letters + bytes(5 - len(letters)))

    def test_preview_matrix_is_accepted_and_ignored(self):
        """preview.matrix is parsed and ignored; the film keeps processing `matrix`."""
        document={'name':'Live','matrix':[1000,24,0,0,1024,0,0,0,1024]}
        for f in self.fixtures():
            status,base=self.load(f,0,200,'200.JSN',json.dumps(document))
            self.assertEqual(status,0)
            plain=self.recipe(f,base)
            self.publish(f,1)
            f.options(200)
            expected=f.processing()
            status,base=self.load(f,0,200,'200.JSN',json.dumps(dict(
                document,preview={'matrix':[1100,-60,-16,-30,1090,-36,12,-80,1092]})))
            self.assertEqual(status,0)
            self.assertEqual(self.recipe(f,base),plain)
            self.publish(f,1)
            f.options(200)
            self.assertEqual(f.processing(),expected)


    def test_published_films_reach_every_native_picker(self):
        fw = film.Firmware(film.DEFAULT_ELF)
        consts = self.consts()
        names = [s['slug'] for s in self.provenance['sources']]
        velvia = names.index('velvia')
        for f in self.fixtures():
            self.assertEqual(self.load(f, 0, 200, '200A.JSN', '{"name":"Alpha","icon":"velvia"}')[0], 0)
            self.assertEqual(self.load(f, 1, 209, '209B.JSN', '{"name":"Beta","description":"Second line"}')[0], 0)
            self.publish(f, 2)
            icon_names = self.addr(f, 'film_icon_names')
            velvia_icons = struct.unpack('<II', f.h.read(icon_names + 12*velvia + 4, 8))
            custom_icons = (consts['FILM_CUSTOM_ICON_PICKER'], consts['FILM_CUSTOM_ICON_Q'])
            card_first = film.gen.FIRST + film.gen.PROFILE_COUNT
            child_first = len(film.gen.CHOICES) + film.gen.PROFILE_COUNT
            for children, records, slots in film.gen.MENUS:
                for slot in slots:
                    node = slot-0x18
                    with self.subTest(build=f.build, node=hex(node)):
                        self.assertEqual(f.call(0xf5b01c, (0x39, node, 0)), child_first + 2)
                        keys = [f.get(f.get(slot)+i*8) for i in range(child_first + 3)]
                        # Card films are keyed by their conversion row, as
                        # stock films are by theirs; the converter maps the row to the ID.
                        self.assertEqual(keys, self.picker_order() +
                                         [card_first, card_first + 9, film.gen.END])
                        for key, film_id in ((card_first, 200), (card_first + 9, 209)):
                            self.assertEqual(f.call(0x8a1638, (0x19a, key, 0, 3)), film_id)
                        namespace, setting = fw.u32(node), fw.u32(node+8)
                        f.put(0xca6cf0, 0x1d)
                        for index, selected, name, icons in ((child_first, card_first, 'Alpha', velvia_icons),
                                                             (child_first + 1, card_first + 9, 'Beta', custom_icons)):
                            # Third argument: the choice's child index after the built-in entries.
                            self.assertEqual(f.call(0xf5a5fc, (namespace, setting, index, f.aux)), 1)
                            self.assertEqual(f.get(f.aux), selected)
                            if fw.u32(records+5*4) == 0xff00042a:
                                self.assertEqual(f.call(0xf5a9f0, (namespace, setting, selected, 5)), icons[0])
                            resource = f.call(0xf5a9f0, (namespace, setting, selected, 0))
                            if records == 0xa941b0:
                                self.assertEqual(resource, icons[1])
                                continue
                            if any(fw.u32(slot-0x18) == 1 for slot in slots):
                                self.assertEqual(resource, icons[0])
                                self.assertEqual(f.call(0x1b386e4, (resource,)), 5)
                                resource = f.call(0xf5a9f0, (namespace, setting, selected, 1))
                            self.assertEqual(f.call(0x1b386e4, (resource,)), 1)
                            text = f.call(0x1b38748, (resource, 0))
                            self.assertEqual(f.h.read(text, 2*len(name)+2), text_words(name) + b'\0\0')
            # Descriptions: explicit lines, and the default naming the file.
            first = consts['FILM_USER_DESCRIPTION_FIRST']
            self.assertEqual(f.call(0x1b3cf38, (first,)), 1)
            self.assertEqual(f.h.read(f.call(0x1b3d2d8, (first, 0)), 2*len('200A.JSN')),
                             description_words('200A.JSN'))
            self.assertEqual(f.call(0x1b3d2d8, (first, 1)), 0)
            self.assertEqual(f.h.read(f.call(0x1b3d2d8, (first+1, 0)), 2*len('Second line')),
                             description_words('Second line'))
            self.assertEqual(f.call(0x1b3cf38, (first+2,)), 1)       # unused slot: one empty line
            self.assertEqual(f.get(f.call(0x1b3d2d8, (first+2, 0))) & 0xffff, 0)
            # Unpublishing retains the parent icons and all stock picker text.
            self.publish(f, 0)
            for children, records, slots in film.gen.MENUS:
                self.assertEqual(f.call(0xf5b01c, (0x39, slots[0]-0x18, 0)),
                                 len(film.gen.CHOICES) + film.gen.PROFILE_COUNT)
                published = f.get(slots[0]+4)
                for row, value in enumerate(film.gen.CHOICES):
                    at = self.picker_order().index(value)
                    expected = bytearray(fw.read(records+row*32, 32))
                    if any(fw.u32(slot-0x18) == 1 for slot in slots):
                        icon = fw.u32(film.gen.MENUS[1][1] + row*32 + 20)
                        struct.pack_into('<I', expected, 0, icon)
                    self.assertEqual(f.h.read(published+at*32, 32), expected, value)

    def test_copies_process_exactly_like_their_source(self):
        """A card film with base=provia (or eterna, acros) processes byte-for-byte like PROVIA (ETERNA, ACROS).

        Card films, like the X100VI ones, use one recipe in both colour spaces;
        stock PROVIA switches to its AdobeRGB matrix, so its copy matches in sRGB only."""
        for f in self.fixtures():
            reference = film.Fixture()
            for slug, native, spaces in (('provia', 0, (0,)), ('eterna', 14, (0, 1)), ('velvia', 3, (0,)),
                                         ('classic-chrome', 13, (0,)), ('pro-neg-hi', 12, (0,)),
                                         ('acros', 19, (0, 1)), ('neutral', 23, (0, 1))):
                status,base=self.load(f,0,200,'200.JSN',json.dumps({'name':'Copy','base':slug,'icon':slug}))
                self.assertEqual(status,0)
                icon_index=[row['slug'] for row in self.provenance['sources']].index(slug)
                self.assertEqual(f.h.read(base+ICONS,8),
                                 f.h.read(self.addr(f,'film_icon_names')+12*icon_index+4,8))
                self.publish(f, 1)
                for colour_space in spaces:
                    with self.subTest(build=f.build, slug=slug, colour_space=colour_space):
                        f.options(200, o10c=colour_space)
                        source = film.Fixture(f.build) if native else reference
                        source.options(native, o10c=colour_space)
                        self.assertEqual(f.processing(), source.processing())
                        self.assertEqual(f.gain_table(), source.gain_table())

    def test_unloaded_card_film_processes_as_provia(self):
        for f in self.fixtures():
            reference = film.Fixture()
            self.publish(f, 0)
            for selected in (200, 215):
                f.options(selected)
                reference.options(0)
                self.assertEqual(f.processing(), reference.processing())

    def test_full_card_catalog_preserves_native_menu_tables(self):
        # The hero loads every card slot before entering FUNCTION (Fn) SETTING.
        # A separately authored FILM_COUNT once exceeded the generated table
        # capacity: record terminators overwrote film_children with 0xffffffff,
        # which stock then traversed as child-node pointers at 0xf5b058.
        builtins = len(film.gen.NAMES)
        keys = (self.picker_order() +
                list(range(film.gen.FIRST + builtins,
                           film.gen.FIRST + builtins + film.gen.USER_CAPACITY)))
        for f in self.fixtures():
            for slot, ident in enumerate(film.gen.USER_IDS):
                self.assertEqual(self.load(f, slot, ident, f'{ident}.JSN', '{"name":"Card"}')[0], 0)
            # Exercise both a full publication and shrinking/reloading it.
            for count in (film.gen.USER_CAPACITY, 0, film.gen.USER_CAPACITY):
                with self.subTest(build=f.build, count=count):
                    self.publish(f, count)
                    size = len(film.gen.CHOICES) + builtins + count
                    children = self.addr(f, 'film_children')
                    self.assertEqual(f.h.read(children, 8 * (size + 1)),
                        b''.join(struct.pack('<II', key, 0) for key in keys[:size] + [film.gen.END]))
                    for index, (_, _, slots) in enumerate(film.gen.MENUS):
                        records = self.addr(f, f'film_records_{index}')
                        self.assertLessEqual(32 * (size + 1), f.sym[f'film_records_{index}']['size'])
                        self.assertEqual(f.h.read(records + 32 * size, 32), b'\xff' * 32)
                        for slot in slots:
                            self.assertEqual(f.call(0xf5b01c, (0x39, slot - 0x18, 0)), size)
                    # Stock summary walks sibling child pointers too, as the
                    # shooting menu does before the hero reaches its Fn picker.
                    self.assertEqual(f.call(0xf5a458, (1, 0x19a, f.aux)), 1)
                    self.assertEqual(f.get(f.aux), size)

    def test_card_ids_convert_and_are_available(self):
        fw = film.Firmware(film.DEFAULT_ELF)
        modes = [fw.u32(0xab3ba4+i*4) for i in range(23)]
        for f in self.fixtures():
            for selected in (200, 207, 215):
                for setting in (0x19a, 0x19d):
                    for mode in modes:
                        self.assertEqual(f.call(0x8b6a20, (mode, setting, selected)),
                                         f.call(0x8b6a20, (mode, setting, 13)))
                self.assertEqual(f.call(0x8b68bc, (0x19a, selected, 1, 3)), selected)
                # Format 0 is the conversion row after the stock and generated profiles.
                first_card_row = film.gen.FIRST + film.gen.PROFILE_COUNT
                self.assertEqual(f.call(0x8b68bc, (0x19a, selected, 1, 0)),
                                 first_card_row + selected - film.gen.USER_FIRST)
                self.assertEqual(f.call(0x8b68bc, (0x19a, selected - 3, 2, 1)), selected)


if __name__ == '__main__':
    unittest.main(verbosity=2)
