"""Recipe clarity: parse, save, recall, edit detection and previews.

Runs compiled C with the existing stock-settings fixture. No USB.
"""
import json
from pathlib import Path
import struct
import sys

from decomp.mods.recipes.tests import test_core as core

CLARITY = core.CLARITY
CLARITY_FIELD = core.CLARITY_FIELD


class ClarityRecipeTests(core.stock.StockRecipeTestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = core.film.modtest.runtime('recipes')
        cls.manifest = core.film.modtest.load_manifest(cls.build)
        cls.symbols = {s['name']: int(s['address'], 16) for s in cls.manifest['symbols']}

    mod_fixture = core.CoreTests.mod_fixture
    call = core.CoreTests.call
    setUp = core.CoreTests.setUp
    string = core.CoreTests.string
    parse = core.CoreTests.parse
    format = core.CoreTests.format

    def recipe(self, f, **values):
        status, r, _ = self.parse(f, dict(name='Clear', **values))
        self.assertEqual(status, 0, values)
        return r

    def current(self, f):
        return struct.unpack('<i', f.h.read(f.sym['clarity_value'], 4))[0]

    def test_every_strength_round_trips_and_applies(self):
        f = self.mod_fixture()
        for value in range(-5, 6):
            r = self.recipe(f, clarity=value)
            self.assertEqual(struct.unpack('<b', f.h.read(r+CLARITY, 1))[0], value)
            self.call(f, 'recipes_apply_preview', (r,))
            self.assertEqual(self.current(f), value)
            text = self.format(f, r)
            self.assertEqual(json.loads(text).get('clarity', 0), value)
            if value == 0:
                self.assertNotIn('clarity', json.loads(text), 'zero is the default and is omitted')
            status, again, _ = self.parse(f, text)
            self.assertEqual(status, 0)
            self.assertEqual(f.h.read(again+CLARITY, 1), f.h.read(r+CLARITY, 1))

    def test_old_files_without_the_key_load_as_zero(self):
        f = self.mod_fixture()
        r = self.recipe(f, film_simulation='Classic Chrome')
        self.assertEqual(f.h.read(r+CLARITY, 1), b'\0')

    def test_refusals_leave_the_output_unchanged(self):
        f = self.mod_fixture()
        r = self.recipe(f, clarity=-2)
        before = f.h.read(r, core.RECIPE_SIZE)
        report = f.h.alloc(core.REPORT_SIZE)
        for values in (dict(clarity=6), dict(clarity=-6), dict(clarity='High'), dict(clarity=1.5)):
            text = json.dumps(dict(name='Invalid', **values))
            status = self.call(f, 'recipes_parse', (r, self.string(f, text), len(text), report))
            self.assertLess(status, 0, values)
            self.assertEqual(f.h.read(r, core.RECIPE_SIZE), before)

    def test_capture_change_review_and_preview_restore(self):
        f = self.mod_fixture()
        a = self.recipe(f)
        b = self.recipe(f, clarity=-2)
        self.assertEqual(self.call(f, 'recipes_apply', (a, 0)), 0)
        self.assertEqual(core.edited_fields(self, f, b) & CLARITY_FIELD, CLARITY_FIELD)
        self.assertEqual(core.edited_fields(self, f, a) & CLARITY_FIELD, 0)
        rows = f.h.alloc(28)
        self.assertEqual(self.call(f, 'recipes_custom_rows', (a, b, core.fields_arg(f, CLARITY_FIELD), rows)), 1)
        self.assertEqual(self.call(f, 'recipes_custom_rows', (b, b, core.fields_arg(f, CLARITY_FIELD), rows)), 0)
        self.call(f, 'recipes_apply_preview', (b,))
        self.assertEqual(core.edited_fields(self, f, a) & CLARITY_FIELD, CLARITY_FIELD)
        self.assertEqual(core.edited_fields(self, f, b) & CLARITY_FIELD, 0)
        snapshot = f.h.alloc(core.CUSTOM_SNAPSHOT_SIZE)
        self.call(f, 'FM_CustomSettings_snapshot', (snapshot, 0))
        self.call(f, 'recipes_apply_preview', (a,))
        self.assertEqual(self.current(f), 0)
        self.call(f, 'FM_CustomSettings_restore', (snapshot,))
        self.assertEqual(self.current(f), -2)
        self.call(f, 'recipes_apply_preview', (a,))
        self.assertEqual(self.current(f), 0)
        self.call(f, 'recipes_apply_preview', (b,))
        self.assertEqual(self.current(f), -2)
        captured = f.h.alloc(core.RECIPE_SIZE)
        self.call(f, 'recipes_capture', (captured, self.string(f, 'Captured'), 0))
        self.assertEqual(f.h.read(captured+CLARITY, 1), f.h.read(b+CLARITY, 1))
