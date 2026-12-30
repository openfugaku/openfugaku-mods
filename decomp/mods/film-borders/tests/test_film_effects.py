"""FILM EFFECTS: the page's rows, and saved settings from before the page.

HALATION, LIGHT LEAKS, FILM BORDERS, NEGATIVE and DATE STAMP moved under one
SHOOTING MENU row after SHADOW TONE (lib/film-effects). Their settings sections and value
names did not change, so a FUJIMOD/SETTINGS.JSN written by the 20261105c card
(integration 4fa73357f9, where they were SHOOTING MENU 0x141, 0x146 and 0x144
and FUJIMOD page key 7) loads unchanged: each section below is decoded by the
linked mods on the Rust CPU and encoded back byte for byte. The walkthrough
walkthroughs/film_effects.py boots the same file on the emulator.
"""
from pathlib import Path
import json
import struct
import unittest

from elftools.elf.elffile import ELFFile

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest  # noqa: E402
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture  # noqa: E402

# The sections of a SETTINGS.JSN with every effect away from its default, as the
# current encoders write them (defaults are omitted).
SETTINGS_20261105C = {
    'halation': ('halation', '{"strength":"strong","color":"red"}', {'halation_strength': 3, 'halation_color': 2}),
    'light-leaks': ('light_leaks', '{"leaks":"strong","color":"rainbow","expired":"on"}',
                    {'light_leaks_level': 2, 'light_leaks_color': 2, 'light_leaks_expired': 1}),
    'film-borders': ('borders', '{"borders":"on","style":"conversion","frame":12}',
                     {'borders_enabled': 1, 'borders_style': 4, 'borders_frame': 12}),
    'film-negative': ('negative', '{"negative":"on"}', {'negative_enabled': 1}),
    'date-stamp': ('date_stamp', '{"on":"on","style":"yellow","format":"time","corner":"left"}',
                   {'date_stamp_on': 1, 'date_stamp_style': 2, 'date_stamp_format': 3, 'date_stamp_corner': 1}),
}
# Each row's key is the ORDER its declaration attaches it with.
ROWS = {'halation_item': (10, 'HALATION'), 'light_leaks_item': (11, 'LIGHT LEAKS'), 'borders_item': (12, 'FILM BORDERS'),
        'negative_item': (13, 'NEGATIVE'), 'date_stamp_item': (14, 'DATE STAMP')}
BORDERS_PAGE = {'borders_enabled_item': 10, 'borders_style_item': 11}


class FilmEffects(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('film-borders')
        # The page is a declared menu attached after SHADOW TONE; the
        # projection assigns its shooting menu key and reports it here.
        cls.keys = {item['name']: item['key'] for item in
                    json.loads((cls.build/'menu-manifest.json').read_text())['items']}
        cls.symbols = modtest.mod.build.read_symbols('app')
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name: s['st_value'] for s in
                                ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})

    def setUp(self):
        self.f = NativeFixture(self.build, extra_sections=('overlay4a', 'overlay4b'))
        self.s = self.symbols

    def item(self, name, words=64):
        return struct.unpack(f'<{words}I', self.f.h.read(self.s[name], 4*words))

    def text(self, address):
        return self.f.h.read(address, 32).split(b'\0')[0].decode()

    def decode(self, prefix, text):
        data = text.encode()
        return self.f.call(self.s[prefix+'_decode'], (self.f.h.alloc(len(data)+1, data=data+b'\0'), len(data)),
                           max_instructions=20_000_000)    # HALATION prepares its kernel on load

    def encode(self, prefix):
        out = self.f.h.alloc(128)
        writer = self.f.h.alloc(36, data=struct.pack('<9I', out, 128, 0, 0, 0, 0, 0, 0, 0))
        status = self.f.call(self.s[prefix+'_encode'], (writer,))
        length = struct.unpack('<I', self.f.h.read(writer+8, 4))[0]
        return status, self.f.h.read(out, length).decode()

    def test_one_shooting_menu_row_opens_the_effects(self):
        parent, key, label = self.item('film_effects_item', 3)
        self.assertEqual((parent, key, self.text(label)),
                         (self.s['ui_shooting_menu_node'], self.keys['film_effects_item'], 'FILM EFFECTS'))
        for name, (row, title) in ROWS.items():
            words = self.item(name)
            with self.subTest(name):
                self.assertEqual(words[0], 0, 'a page row, not a SHOOTING MENU row')
                self.assertEqual((words[1], self.text(words[2])), (row, title))
                self.assertIn(self.s['film_effects_item'], words, 'its parent is FILM EFFECTS')
        for name, row in BORDERS_PAGE.items():
            words = self.item(name)
            self.assertEqual(words[1], row)
            self.assertIn(self.s['borders_item'], words, 'BORDERS and STYLE stay on FILM BORDERS')
        self.assertNotIn(self.s['borders_item'], self.item('negative_item'), 'NEGATIVE left FILM BORDERS')

    def test_settings_from_20261105c_load_unchanged(self):
        for section, (prefix, text, values) in SETTINGS_20261105C.items():
            with self.subTest(section):
                settings = self.s[prefix+'_settings']
                self.assertEqual(self.text(self.f.get(settings)), section, 'the section name is unchanged')
                self.assertEqual(self.decode(prefix, text), 1)
                self.assertEqual({name: self.f.get(self.s[name]) for name in values}, values)
                self.assertEqual(self.encode(prefix), (0, text), 'saved back byte for byte')


if __name__ == '__main__':
    unittest.main()
