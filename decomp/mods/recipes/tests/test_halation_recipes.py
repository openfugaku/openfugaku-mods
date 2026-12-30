"""Recipe halation values, saving, recall, edit detection and previews.

Runs compiled C with the existing stock-settings fixture. No USB.
"""
import json
from pathlib import Path
import struct
import sys

from decomp.mods.recipes.tests import test_core as core

HALATION = core.HALATION
HALATION_FIELD = core.HALATION_FIELD


class HalationRecipeTests(core.stock.StockRecipeTestCase):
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
    custom_values = core.CoreTests.custom_values

    def recipe(self, f, **values):
        status, r, _ = self.parse(f, dict(name='Halo', **values))
        self.assertEqual(status, 0, values)
        return r

    def current(self, f):
        return f.get(f.sym['halation_strength']), f.get(f.sym['halation_color'])

    def size(self, f):
        return f.get(f.sym['halation_size'])

    def test_all_current_keys_round_trip_and_apply(self):
        f = self.mod_fixture()
        for s, strength in enumerate(('off', 'weak', 'medium', 'strong', 'ultra')):
            for c, color in enumerate(('warm', 'neutral', 'red')):
                r = self.recipe(f, halation_strength=strength, halation_color=color)
                self.assertEqual(self.custom_values(f, r, HALATION), (s, c))
                self.call(f, 'recipes_apply_preview', (r,))
                self.assertEqual(self.current(f), (s, c))
                text = self.format(f, r)
                output = json.loads(text).get('halation', {})
                self.assertEqual(output.get('strength', 'off'), strength)
                self.assertEqual(output.get('color', 'warm'), color)
                status, again, _ = self.parse(f, text)
                self.assertEqual(status, 0)
                self.assertEqual(f.h.read(again+HALATION, 2), f.h.read(r+HALATION, 2))

    def test_size_round_trips_and_applies(self):
        f = self.mod_fixture()
        for z, size in enumerate(('realistic', 'medium', 'large')):
            r = self.recipe(f, halation_strength='weak', halation_size=size)
            self.assertEqual(self.custom_values(f, r, HALATION, 3), (1, 0, z))
            self.call(f, 'recipes_apply_preview', (r,))
            self.assertEqual(self.size(f), z)
            output = json.loads(self.format(f, r))['halation']
            self.assertEqual(output.get('size', 'realistic'), size)
        status, _, _ = self.parse(f, dict(name='Old', halation_size='Large'))
        self.assertLess(status, 0)

    def test_capitalized_names_are_refused(self):
        f = self.mod_fixture()
        for name in ('Off', 'Weak', 'Medium', 'Strong', 'Ultra'):
            with self.subTest(name=name):
                status, _, _ = self.parse(f, dict(name='Old', halation_strength=name))
                self.assertLess(status, 0)

    def test_processor_overrides_preserve_other_processors(self):
        f = self.mod_fixture()
        source = dict(name='Layered', halation_strength='weak',
                      overrides=dict(exr2=dict(halation_strength='strong'), xprocessor5=dict(halation_strength='medium')))
        r = self.recipe(f, **{k: v for k, v in source.items() if k != 'name'})
        self.assertEqual(self.custom_values(f, r, HALATION)[0], 3)
        text = self.format(f, r, json.dumps(source))
        self.assertEqual(json.loads(text)['overrides']['xprocessor5'], {'halation': {'strength': 'medium'}})
        status, again, _ = self.parse(f, text)
        self.assertEqual(status, 0)
        self.assertEqual(self.custom_values(f, again, HALATION)[0], 3)

    def test_refusals_leave_the_output_unchanged(self):
        f = self.mod_fixture()
        r = self.recipe(f, halation_strength='weak', halation_color='red')
        before = f.h.read(r, core.RECIPE_SIZE)
        report = f.h.alloc(core.REPORT_SIZE)
        for values in (dict(halation_strength='Heavy'), dict(halation_color='Blue')):
            text = json.dumps(dict(name='Invalid', **values))
            status = self.call(f, 'recipes_parse', (r, self.string(f, text), len(text), report))
            self.assertLess(status, 0)
            self.assertEqual(f.h.read(r, core.RECIPE_SIZE), before)

    def test_capture_change_review_and_preview_restore(self):
        f = self.mod_fixture()
        a = self.recipe(f)
        b = self.recipe(f, halation_strength='weak', halation_color='red')
        self.assertEqual(self.call(f, 'recipes_apply', (a, 0)), 0)
        self.assertEqual(core.edited_fields(self, f, b) & HALATION_FIELD, HALATION_FIELD)
        rows = f.h.alloc(2*28)
        self.assertEqual(self.call(f, 'recipes_custom_rows', (a, b, core.fields_arg(f, HALATION_FIELD), rows)), 2)
        self.call(f, 'recipes_apply_preview', (b,))
        self.assertEqual(core.edited_fields(self, f, a) & HALATION_FIELD, HALATION_FIELD)
        self.assertEqual(core.edited_fields(self, f, b) & HALATION_FIELD, 0)
        snapshot = f.h.alloc(core.CUSTOM_SNAPSHOT_SIZE)
        self.call(f, 'FM_CustomSettings_snapshot', (snapshot, 0))
        self.call(f, 'recipes_apply_preview', (a,))
        self.call(f, 'FM_CustomSettings_restore', (snapshot,))
        self.assertEqual(self.current(f), (1, 2))
        self.assertEqual(f.get(f.sym['halation_ready']), 1 | 2 << 8 | 1 << 16)
        captured = f.h.alloc(core.RECIPE_SIZE)
        self.call(f, 'recipes_capture', (captured, self.string(f, 'Captured'), 0))
        self.assertEqual(f.h.read(captured+HALATION, 2), f.h.read(b+HALATION, 2))
