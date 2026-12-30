#!/usr/bin/env python3
"""Film editor operations (film_edit.c), strict Rust DriverHarness; no camera.

Calls the mod's own edit, format and parse routines on recipes in mod
memory: group copies and source detection, the white lock, handle moves,
saturation/rotation, and a save -> parse round trip.
"""
import importlib.util
import json
import struct
import unittest

from decomp.mods.lib.tests import card_film_fixture as cards
film = cards.film
RECIPE_SIZE, FILM_SIZE = cards.RECIPE_SIZE, cards.FILM_SIZE
GROUP_CURVE, GROUP_COLOUR, GROUP_CHROMA, GROUP_LUMA = range(4)


def unpack(raw):
    matrix = struct.unpack_from('<9h', raw, 0)
    chroma = struct.unpack_from('<4h', raw, 18)
    bounds = struct.unpack_from('<4B', raw, 26)
    corrections = struct.unpack_from('<5h', raw, 30)
    gains = struct.unpack_from('<5H', raw, 40)
    segments = struct.unpack_from('<9B', raw, 50)
    points = struct.unpack_from('<28H', raw, 60)
    return dict(matrix=matrix, chroma=chroma, bounds=bounds, corrections=corrections, gains=gains,
                segments=segments, points=points)


class Editor(unittest.TestCase):
    # Fixture helpers of the card-film tests, without inheriting their test cases.
    setUpClass = classmethod(cards.CardFixture.setUpClass.__func__)
    fixtures, addr, poke, load = (cards.CardFixture.fixtures, cards.CardFixture.addr,
                                  cards.CardFixture.poke, cards.CardFixture.load)
    publish, recipe = cards.CardFixture.publish, cards.CardFixture.recipe

    def signed(self, value):
        return struct.unpack('<i', struct.pack('<I', value))[0]

    def film_base(self, f, slot):
        return self.addr(f, 'film_users') + 8 + slot*cards.FILM_SIZE

    def test_group_copy_and_source_detection(self):
        names = [s['slug'] for s in self.provenance['sources']]
        for f in self.fixtures():
            _, base = self.load(f, 0, 200, '200.JSN', '{"name":"Mix","base":"provia"}')
            recipe = base + cards.RECIPE
            for group in range(4):
                self.assertEqual(self.signed(f.call(self.addr(f, 'FM_FilmSources_ofGroup'), (recipe, group))),
                                 names.index('provia'))
            velvia = self.addr(f, 'film_sources') + names.index('velvia')*RECIPE_SIZE
            f.call(self.addr(f, 'FM_FilmEdit_copyGroup'), (recipe, velvia, GROUP_CURVE))
            self.assertEqual(self.signed(f.call(self.addr(f, 'FM_FilmSources_ofGroup'), (recipe, GROUP_CURVE))),
                             names.index('velvia'))
            self.assertEqual(self.signed(f.call(self.addr(f, 'FM_FilmSources_ofGroup'), (recipe, GROUP_COLOUR))),
                             names.index('provia'))
            f.call(self.addr(f, 'FM_FilmEdit_moveHandle'), (recipe, 4, 96))
            self.assertEqual(self.signed(f.call(self.addr(f, 'FM_FilmSources_ofGroup'), (recipe, GROUP_CURVE))), -1)

    def test_white_lock_keeps_row_sums(self):
        for f in self.fixtures():
            _, base = self.load(f, 0, 200, '200.JSN', '{"name":"Lock","base":"classic-chrome"}')
            recipe = base + cards.RECIPE
            before = unpack(self.recipe(f, base))['matrix']
            for cell, delta in ((1, 40), (4, -24), (8, 17), (6, -8)):
                f.call(self.addr(f, 'FM_FilmEdit_matrixCell'), (recipe, cell, delta & 0xffffffff))
            after = unpack(self.recipe(f, base))['matrix']
            for row in range(3):
                self.assertEqual(sum(before[3*row:3*row+3]), sum(after[3*row:3*row+3]))
            self.assertEqual(after[1], before[1] + 40)

    def test_handle_moves_with_its_neighbors(self):
        for f in self.fixtures():
            _, base = self.load(f, 0, 200, '200.JSN', '{"name":"Curve"}')
            recipe = base + cards.RECIPE
            before = unpack(self.recipe(f, base))['points']
            f.call(self.addr(f, 'FM_FilmEdit_moveHandle'), (recipe, 3, 200))
            after = unpack(self.recipe(f, base))['points']
            self.assertEqual([a-b for a, b in zip(after, before)],
                             [0]*8 + [200, 200, 200] + [0]*17)
            f.call(self.addr(f, 'FM_FilmEdit_moveHandle'), (recipe, 9, 5000))     # clamps at 16383
            self.assertEqual(unpack(self.recipe(f, base))['points'][27], 16383)

    def test_saturation_and_rotation(self):
        for f in self.fixtures():
            _, base = self.load(f, 0, 200, '200.JSN', '{"name":"Sat","chroma":[1000,0,0,1000]}')
            recipe = base + cards.RECIPE
            f.call(self.addr(f, 'FM_FilmEdit_saturation'), (recipe, 10))
            self.assertEqual(unpack(self.recipe(f, base))['chroma'], (1100, 0, 0, 1100))
            f.call(self.addr(f, 'FM_FilmEdit_rotate'), (recipe, 5))
            a, b, c, d = unpack(self.recipe(f, base))['chroma']
            self.assertEqual((a, d), (1095, 1095))     # 1100 cos 5 degrees
            self.assertEqual((b, c), (-96, 95))        # 1100 sin 5 degrees, rounded toward -inf

    def test_save_then_parse_round_trip(self):
        for f in self.fixtures():
            text = ('{"name":"Round Trip","base":"nostalgic-neg","icon":"eterna","description":"Line one\\nLine two","luma":{"shift":[12,-8,0,40,-1024]}}')
            _, base = self.load(f, 0, 204, '204ROUND.JSN', text)
            out = f.h.alloc(4096)
            result=f.h.call(self.addr(f,'FM_FilmDocument_format'),(base,0,out,4096),
                            max_instructions=2000000,record_stores=True)
            self.assertIsNone(result['failure']);self.assertTrue(result['returned'])
            f.results.append(dict(entry='FM_FilmDocument_format',harness=result))
            length=result['return_value']
            self.assertEqual(length, 4094)
            saved = f.h.read(out, length)
            self.assertTrue(saved.startswith(b'{\n  "name": "Round Trip",\n'))
            self.assertEqual(json.loads(saved)['name'],'Round Trip')
            self.assertIn('combined',json.loads(saved)['tone_curve'])
            self.assertEqual(json.loads(saved)['luma']['shift'],[12,-8,0,40,-1024])
            self.assertEqual(saved.rstrip(b'\n').count(b'\n\n'), 0)
            _, again = self.load(f, 1, 204, '204ROUND.JSN', saved.decode('ascii'))
            self.assertEqual(self.recipe(f, again), self.recipe(f, base))
            self.assertEqual(f.h.read(again + cards.ICONS, 8), f.h.read(base + cards.ICONS, 8))
            self.assertEqual(f.h.read(again + cards.NAME, 28), f.h.read(base + cards.NAME, 28))
            self.assertEqual(f.h.read(again + cards.LINES, 4+2*3*41), f.h.read(base + cards.LINES, 4+2*3*41))
            name = f.h.alloc(16)
            n = f.call(self.addr(f, 'FM_FilmDocument_fileName'), (base, name))
            self.assertEqual(f.h.read(name, n+1), b'204ROUND.JSN\0')


if __name__ == '__main__':
    unittest.main(verbosity=2)
