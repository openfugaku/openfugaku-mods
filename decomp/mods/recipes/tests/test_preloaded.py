"""Host-only checks of the optional preloaded recipe files."""
import json
import re
import unittest
from pathlib import Path

import jsonschema

ROOT = Path(__file__).resolve().parents[2]
FILES = sorted((ROOT / 'recipes/optional/preloaded/FUJIMOD/RECIPES').glob('*.JSN'))
# Shipped beside the built-in LEICA X film; copied into the preloaded folder
# on cards (CARD-BUILD.md).
LEICAX = ROOT / 'card-films/builtin/leica-x/FUJIMOD/RECIPES/LEICAX.JSN'
SCHEMA = json.loads((ROOT / 'lib/settings/generated/recipe-file.schema.json').read_text())
# card.c lists at most 255 files; LEICAX and three user recipes must still fit.
LIMIT = 255 - 1 - 3


class PreloadedRecipes(unittest.TestCase):
    def test_short_unique_filenames(self):
        self.assertTrue(FILES)
        for path in FILES:
            self.assertRegex(path.name, r'^[A-Z0-9_]{1,8}\.JSN$')
        stems = [path.stem for path in FILES]
        self.assertEqual(len(stems), len(set(stems)))
        self.assertLessEqual(len(FILES), LIMIT)

    def test_schema_credit_and_names(self):
        names = set()
        for path in FILES:
            doc = json.loads(path.read_text())
            jsonschema.validate(doc, SCHEMA)
            self.assertTrue(doc['author'] and doc['source_url'].startswith('https://'), path.name)
            self.assertIs(doc.get('protected'), True, path.name)
            self.assertNotIn(doc['name'], names)
            names.add(doc['name'])


    def test_every_preloaded_recipe_sets_iso_auto(self):
        # A recipe without an ISO showed and applied ISO 200 on the camera
        # (LEICAX, card 20261107). Every preloaded recipe, LEICAX included,
        # sets ISO AUTO with an AUTO ISO 1 preset and names its author.
        for path in FILES + [LEICAX]:
            doc = json.loads(path.read_text())
            with self.subTest(recipe=path.name):
                shooting = doc.get('shooting', {})
                self.assertEqual(shooting.get('iso'), 'auto_1')
                self.assertEqual(set(shooting.get('auto_iso', {}).get('preset_1', {})), {'base', 'maximum', 'min_shutter_denominator'})
                self.assertTrue(doc.get('author'))
                self.assertIs(doc.get('protected'), True)
        jsonschema.validate(json.loads(LEICAX.read_text()), SCHEMA)

    def test_every_body_can_read_them(self):
        # The X-T3 refuses files over 2 KB and half-step HIGHLIGHT/SHADOW
        # (xp4/README.md); half steps for EXR II carry whole-step
        # overrides.xprocessor4.
        for path in FILES + [LEICAX]:
            doc = json.loads(path.read_text())
            with self.subTest(recipe=path.name):
                self.assertLessEqual(path.stat().st_size, 2048)
                effective = {**doc, **doc.get('overrides', {}).get('xprocessor4', {})}
                for key in ('highlight', 'shadow'):
                    self.assertEqual(effective.get(key, 0), int(effective.get(key, 0)), key)


if __name__ == '__main__':
    unittest.main()
