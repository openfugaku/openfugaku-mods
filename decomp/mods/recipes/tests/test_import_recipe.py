"""Host-only checks of import_recipe.py on page layouts recipe sites use."""
import importlib.util
import io
import json
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

import jsonschema

MOD = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('recipes_import_recipe', MOD/'import_recipe.py')
ir = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = ir
spec.loader.exec_module(ir)
SCHEMA = json.loads((MOD.parent/'lib/settings/generated/recipe-file.schema.json').read_text())

# "Setting: value" lines in one paragraph, the film on its own line (Fuji X Weekly).
LINES = '''<html><head><meta property="og:title" content="My Fujifilm X-T1 (X-Trans II) Kodachrome 64 Film Simulation Recipe" />
<meta property="og:site_name" content="FUJI X WEEKLY" /></head><body><article>
<p>An introduction that mentions Classic Chrome in a sentence.</p>
<p>Classic Chrome<br />Dynamic Range: DR400<br />Highlight: +2 (High)<br />Shadow: +1 (Medium-High)<br />
Color: 0 (Medium)<br />Sharpness: 0 (Medium)<br />Noise Reduction: -2 (Low)<br />
White Balance: Daylight, 0 Red &amp; -3 Blue<br />ISO: Auto, up to ISO 3200</p>
<p>Example photographs:</p></article></body></html>'''

# Number-over-label cards and dt/dd rows (filmsimrecipes.com).
CARDS = '''<html><head><meta property="og:title" content="California Hues &#8212; Classic Negative recipe | Filmsim Recipes" />
<script type="application/ld+json">{"@graph":[{"@type":"Article","author":{"@type":"Person","name":"Mohammad","sameAs":"https://instagram.com/moesdeph"}}]}</script>
</head><body><div class="base"><div><div class="bl">Film simulation</div><div class="bv">Classic Negative</div></div>
<div class="dr"><div class="k">DR400</div><div class="l">Dynamic range</div></div></div>
<div class="spec"><dl><div class="row"><dt>Grain Effect</dt><dd>Strong / Large</dd></div>
<div class="row"><dt>Color Chrome Effect</dt><dd>Strong</dd></div><div class="row"><dt>Color Chrome FX Blue</dt><dd>Weak</dd></div>
<div class="row"><dt>White Balance</dt><dd>Auto, +2 Red, -4 Blue</dd></div>
<div class="row"><dt>ISO</dt><dd>Auto, ISO 640 up to ISO 6400</dd></div><div class="row"><dt>Exposure Comp.</dt><dd>0 to 1</dd></div></dl></div>
<div class="adj"><div class="ah">Adjustments</div><div class="agrid">
<div class="ac"><div class="n">-1</div><div class="t">Highlight</div></div><div class="ac"><div class="n">+1.5</div><div class="t">Shadow</div></div>
<div class="ac"><div class="n">+4</div><div class="t">Color</div></div><div class="ac"><div class="n">-1</div><div class="t">Sharpness</div></div>
<div class="ac"><div class="n">-4</div><div class="t">Noise Red.</div></div><div class="ac"><div class="n">0</div><div class="t">Clarity</div></div>
</div></div></body></html>'''

# A label/value table with non-breaking hyphens (film.recipes).
TABLE = '''<html><head><meta property="og:title" content="Yakisugi Film Recipe, by Mehdi Berrada" /></head><body>
<h2>Yakisugi Film Recipe Settings</h2><table class="recipe-settings"><tbody>
<tr><td>Film Simulation</td><td>Classic Chrome</td></tr><tr><td>Grain Effect</td><td>Strong, Large</td></tr>
<tr><td>Col. Chr. Effect</td><td>Off</td></tr><tr><td>Col. Chr. Blue</td><td>Off</td></tr>
<tr><td>White Balance</td><td>7500K, 0 Red, 0 Blue</td></tr><tr><td>Dynamic Range</td><td>DR200</td></tr>
<tr><td>Highlights</td><td>0</td></tr><tr><td>Shadows</td><td>2</td></tr><tr><td>Colour</td><td>&#8209;3</td></tr>
<tr><td>Sharpness</td><td>&#8209;1</td></tr><tr><td>ISO N.R.</td><td>&#8209;4</td></tr><tr><td>Clarity</td><td>0</td></tr>
<tr><td>EV Comp.</td><td>0</td></tr></tbody></table></body></html>'''

# Pasted text, an X-Trans V recipe with a tone curve and half steps.
TEXT = '''FILM SIMULATION: CLASSIC Neg.
GRAIN EFFECT: WEAK, SMALL
COLOR CHROME EFFECT: STRONG
COLOR CHROME FX BLUE: OFF
SMOOTH SKIN EFFECT: OFF
WHITE BALANCE: AUTO/ R +1, B -5
DYNAMIC RANGE: DR400
D RANGE PRIORITY: OFF
TONE CURVE: H +0.5, S -1.5
COLOR: -1
SHARPNESS: -2
HIGH ISO NR: -4
CLARITY: -2
'''

# Two recipes on one page, and an Acros recipe that leaves the filter open.
TWO = '''<html><head><meta property="og:title" content="First Fujifilm X-T1 Film Simulation Recipes" /></head><body>
<p>Film Simulation: Classic Chrome<br />Dynamic Range: DR400<br />Highlight: +1<br />Shadow: +1<br />Color: +2<br />
Sharpness: 0<br />Noise Reduction: -2<br />White Balance: Auto, -1 Red &amp; -2 Blue<br />ISO: Auto up to ISO 6400</p>
<p>Acros (+Y, +R, +G)<br />Dynamic Range: DR200<br />Highlight: 0<br />Shadow: +3<br />Noise Reduction: -4<br />
Sharpening: +1<br />Clarity: +4<br />Grain Effect: Strong, Large<br />White Balance: Daylight,+9 Red &amp; -9 Blue<br />
ISO: ISO 1600 &#8211; 12800<br />Monochromatic Color: WC +2 &amp; MG -1</p></body></html>'''


def one(text, url=''):
    page = ir.read_page(text, url)
    recipes = ir.extract(page)
    return page, recipes


class ImportRecipe(unittest.TestCase):
    def build(self, text, url='https://example.com/recipe/'):
        page, recipes = one(text, url)
        self.assertEqual(len(recipes), 1)
        doc, mapped = ir.build(recipes[0], page)
        jsonschema.validate(doc, SCHEMA)
        return doc, mapped

    def test_setting_lines(self):
        doc, mapped = self.build(LINES, 'https://fujixweekly.com/2020/02/03/kodachrome-64/')
        preloaded = json.loads((MOD/'optional/preloaded/FUJIMOD/RECIPES/KODACH64.JSN').read_text())
        for key in ('film_simulation', 'dynamic_range', 'white_balance', 'highlight', 'shadow', 'color',
                    'sharpness', 'noise_reduction', 'shooting'):
            self.assertEqual(doc[key], preloaded[key], key)
        self.assertEqual(doc['name'], 'Kodachrome 64')
        self.assertEqual(doc['author'], 'Ritchie Roesch (Fuji X Weekly)')
        self.assertEqual(doc['source_attribution'], 'Fuji X Weekly; X-E2 mapping')
        self.assertEqual(mapped.notes, [])

    def test_number_over_label_cards(self):
        doc, mapped = self.build(CARDS, 'https://filmsimrecipes.com/project/california-hues/')
        self.assertEqual(doc['name'], 'California Hues')
        self.assertEqual(doc['author'], 'Mohammad (@moesdeph)')
        self.assertEqual(doc['author_url'], 'https://instagram.com/moesdeph')
        expected = {'film_simulation': 'Classic Negative', 'dynamic_range': 'dr400',
                    'grain': {'roughness': 'strong', 'size': 'large'}, 'color_chrome_effect': 'strong', 'color_chrome_fx_blue': 'weak',
                    'white_balance': {'mode': 'auto', 'shift_red': 2, 'shift_blue': -4},
                    'highlight': -1, 'shadow': 1.5, 'color': 4, 'sharpness': -1, 'noise_reduction': -2,
                    'schema_version': 2, 'shooting': {'iso': 'auto_1', 'auto_iso': {'preset_1': {'base': 640, 'maximum': 6400,
                                                                  'min_shutter_denominator': 60}}}}
        self.assertEqual({k: doc.get(k) for k in expected}, expected)
        self.assertNotIn('clarity', doc)
        self.assertEqual(doc['stock_choices'], {'values': [{'setting': 'noise_reduction', 'value': 'luma_off'}]})
        self.assertIn('NR -4 -> -2 with LUMA NR OFF', mapped.notes)
        self.assertIn('Typical exposure compensation 0 to 1', doc['description'])

    def test_table_rows(self):
        doc, mapped = self.build(TABLE, 'https://film.recipes/2022/08/11/yakisugi-film-recipe-by-mehdi-berrada/')
        self.assertEqual((doc['name'], doc['author'], doc['source_attribution']),
                         ('Yakisugi', 'Mehdi Berrada', 'Film Recipes; X-E2 mapping'))
        self.assertEqual((doc['white_balance']['mode'], doc['white_balance']['kelvin']), ('kelvin', 7700))
        self.assertEqual((doc['color'], doc['sharpness'], doc['shadow']), (-3, -1, 2))
        self.assertNotIn('color_chrome_effect', doc)
        self.assertIn('Kelvin 7500 -> 7700', mapped.notes)
        self.assertIn('ISO not given -> AUTO 1 (200-6400, 1/60)', mapped.notes)
        self.assertNotIn('exposure', doc['description'])

    def test_pasted_text_with_tone_curve(self):
        page, recipes = one(TEXT)
        doc, mapped = ir.build(recipes[0], page, name='The Rewinder', author='Nathalie Boucry')
        jsonschema.validate(doc, SCHEMA)
        self.assertEqual((doc['highlight'], doc['shadow']), (0.5, -1.5))
        self.assertEqual(doc['white_balance'], {'mode': 'auto', 'shift_red': 1, 'shift_blue': -5})
        self.assertEqual((doc['grain'], doc['clarity']), ({'roughness': 'weak', 'size': 'small'}, -2))
        self.assertNotIn('d_range_priority', doc)
        self.assertNotIn('source_url', doc)

    def test_two_recipes_and_open_acros_filter(self):
        page, recipes = one(TWO)
        self.assertEqual(len(recipes), 2)
        doc, mapped = ir.build(recipes[1], page)
        jsonschema.validate(doc, SCHEMA)
        self.assertEqual(doc['film_simulation'], 'Acros Red')
        self.assertEqual((doc['shadow'], doc['sharpness'], doc['clarity']), (2, 1, 4))
        self.assertEqual(doc['monochromatic_color'], {'warm_cool': 2, 'magenta_green': -1})
        self.assertNotIn('color', doc)
        self.assertEqual(doc['shooting'], {'iso': 'auto_1', 'auto_iso': {'preset_1': {'base': 1600, 'maximum': 6400,
                                                          'min_shutter_denominator': 60}}})
        for note in ('Acros (+Y, +R, +G) -> Acros Red', 'Shadow +3 -> +2', 'Auto ISO maximum 12800 -> 6400'):
            self.assertIn(note, mapped.notes)

    def test_shared_labels_and_recipe_order(self):
        page, recipes = one('<p>Sepia<br />Dynamic Range: DR400<br />Highlight &amp; Shadow: +3<br />Grain: Strong<br />'
                            'Color Chrome Effect &amp; Color Chrome Effect Blue: Off<br />Sharpening: -2</p>'
                            '<p>Sepia<br />Dynamic Range DR200<br />Highlight &amp; Shadow: +2<br />Sharpening: -1<br />'
                            'Noise Reduction: -2</p>')
        self.assertEqual(len(recipes), 2)
        first, _ = ir.build(recipes[0], page)
        second, _ = ir.build(recipes[1], page)
        self.assertEqual((first['highlight'], first['shadow'], first['grain']['size']), (2, 2, 'small'))
        self.assertNotIn('color_chrome_effect', first)
        self.assertEqual((second['dynamic_range'], second['highlight'], second['shadow'], second['sharpness']),
                         ('dr200', 2, 2, -1))

    def test_film_names(self):
        for text, film in (('Classic Neg.', 'Classic Negative'), ('PRO Neg. Std', 'Pro Neg. Std'),
                           ('Pro Neg Hi', 'Pro Neg. Hi'), ('Eterna Bleach Bypass', 'Eterna Bleach'),
                           ('ETERNA/Cinema', 'Eterna'), ('Monochrome +Ye', 'Monochrome Yellow'),
                           ('Monochrome', 'Monochrome STD'), ('ACROS+G', 'Acros Green'),
                           ('Nostalgic Neg.', 'Nostalgic Negative'), ('REALA ACE', 'Reala Ace'),
                           ('Velvia/Vivid', 'Velvia'), ('Provia/Standard', 'Provia'), ('Astia/Soft', 'Astia'),
                           ('Sepia', 'Sepia')):
            self.assertEqual(ir.film_name(text), film, text)
        self.assertIsNone(ir.film_name('Kodak Portra'))

    def test_camera_ranges(self):
        raw = ir.Raw({'film_simulation': 'Provia', 'dynamic_range': 'DR-Auto', 'highlight': '-1.75',
                      'shadow': '+4', 'color': '-5', 'sharpness': '+4', 'high_iso_nr': '-3',
                      'white_balance': 'Auto White Priority, R0 B-12', 'iso': 'ISO 3000'})
        doc, mapped = ir.build(raw, ir.Page('', '', {}, [], []))
        jsonschema.validate(doc, SCHEMA)
        self.assertEqual(doc['dynamic_range'], 'dr_auto')
        self.assertEqual((doc['highlight'], doc['shadow'], doc['color'], doc['sharpness'], doc['noise_reduction']),
                         (-2, 2, -4, 2, -2))
        self.assertEqual((doc['white_balance'], doc['shooting']), ({'mode': 'auto', 'shift_red': 0, 'shift_blue': -9},
                                                               {'iso': '3200'}))
        self.assertNotIn('stock_choices', doc)
        self.assertEqual(mapped.notes, ['WB Auto White Priority -> Auto', 'Blue shift -12 -> -9',
                                        'Highlight -1.75 -> -2', 'Shadow +4 -> +2', 'Color -5 -> -4',
                                        'Sharpness +4 -> +2', 'NR -3 -> -2', 'ISO 3000 -> 3200'])

    def test_file_document_nests_every_flat_setting(self):
        auto = {'base': 200, 'maximum': 1600, 'min_shutter_denominator': 60}
        flat = {'v': 1, 'name': 'All', 'film_simulation': 'Acros', 'white_balance': 'kelvin', 'wb_kelvin': 5600,
                'white_balance_red': 1, 'white_balance_blue': -2, 'high_iso_nr': -4, 'grain_roughness': 'weak',
                'grain_size': 'large', 'iso': -2, 'auto_iso1': auto, 'auto_iso2': auto, 'auto_iso3': auto,
                'monochromatic_color': 'WC +2 MG 0', 'overrides': {'xprocessor4': {'high_iso_nr': -3, 'iso': 400}}}
        doc = ir.file_document(flat)
        self.assertEqual(doc, {
            'schema_version': 2, 'name': 'All', 'film_simulation': 'Acros',
            'white_balance': {'mode': 'kelvin', 'kelvin': 5600, 'shift_red': 1, 'shift_blue': -2},
            'noise_reduction': -4, 'grain': {'roughness': 'weak', 'size': 'large'},
            'shooting': {'iso': 'auto_2', 'auto_iso': {'preset_1': auto, 'preset_2': auto, 'preset_3': auto}},
            'monochromatic_color': {'warm_cool': 2, 'magenta_green': 0},
            'overrides': {'xprocessor4': {'noise_reduction': -3, 'shooting': {'iso': '400'}}}})
        jsonschema.validate(doc, SCHEMA)
        self.assertEqual((ir.file_value(doc, 'white_balance_red'), ir.file_value(doc, 'clarity')), (1, None))

    def test_every_iso_has_a_file_value(self):
        for iso in (-3, -2, -1, *ir.ISOS, *ir.XPP.isos):
            jsonschema.validate(ir.file_document({'iso': iso}), SCHEMA)

    def test_refuses_what_the_camera_refuses(self):
        for bad in ({'highlight': 2.5}, {'color': 5}, {'sharpness': 3}, {'white_balance': 'auto_white_priority'},
                    {'white_balance': 'kelvin', 'wb_kelvin': 7500}, {'iso': 300}, {'film_simulation': 'Portra'}):
            with self.assertRaises(ir.RecipeError, msg=bad):
                ir.check({'film_simulation': 'Provia', **bad})

    def test_x_processor_pro_cards(self):
        page, recipes = one(CARDS, 'https://filmsimrecipes.com/project/california-hues/')
        doc, mapped = ir.build(recipes[0], page, camera='X-E3')
        jsonschema.validate(doc, SCHEMA)
        self.assertEqual(doc['source_attribution'], 'Filmsim Recipes; X-E3 mapping')
        # Whole steps away from zero, NR -4 native, AUTO ISO base 200 (recipes/xpp/catalog.c decode()).
        expected = {'highlight': -1, 'shadow': 2, 'color': 4, 'sharpness': -1, 'noise_reduction': -4,
                    'grain': {'roughness': 'strong', 'size': 'large'}, 'color_chrome_fx_blue': 'weak',
                    'shooting': {'iso': 'auto_1', 'auto_iso': {'preset_1': {'base': 200, 'maximum': 6400,
                                               'min_shutter_denominator': 60}}}}
        self.assertEqual({k: doc.get(k) for k in expected}, expected)
        self.assertNotIn('stock_choices', doc)
        self.assertNotIn('overrides', doc)
        self.assertEqual(mapped.notes, ['Shadow +1.5 -> +2', 'Auto ISO base 640 -> 200'])
        self.assertIn('Grain size Large not applied: GRAIN EFFECT on X-Processor Pro has no size', doc['description'])

    def test_x_processor_pro_ranges(self):
        raw = ir.Raw({'film_simulation': 'Provia', 'highlight': '+4', 'shadow': '-3', 'sharpness': '+4',
                      'high_iso_nr': '+4', 'clarity': '-4', 'white_balance': 'Auto', 'iso': 'Auto, up to ISO 2000'})
        doc, mapped = ir.build(raw, ir.Page('', '', {}, [], []), camera='X-T20')
        jsonschema.validate(doc, SCHEMA)
        self.assertEqual((doc['highlight'], doc['shadow'], doc['sharpness'], doc['noise_reduction'], doc['clarity']),
                         (4, -2, 4, 4, -4))
        self.assertEqual(doc['shooting']['auto_iso']['preset_1']['maximum'], 3200)   # rounded up, as the port applies it
        self.assertEqual(mapped.notes, ['Shadow -3 -> -2', 'Auto ISO maximum 2000 -> 3200'])
        self.assertIn('Clarity needs the clarity mod', doc['description'])
        for bad in ({'highlight': 0.5}, {'highlight': 5}, {'high_iso_nr': 5}, {'iso': 64}):
            with self.assertRaises(ir.RecipeError, msg=bad):
                ir.check({'film_simulation': 'Provia', **bad}, ir.XPP)
        ir.check({'film_simulation': 'Provia', 'highlight': 4, 'high_iso_nr': 4, 'iso': 12800}, ir.XPP)
        self.assertIs(ir.profile_for('x-e3'), ir.XPP)

    def test_x_processor_pro_build_mods(self):
        page, recipes = one(CARDS, 'https://filmsimrecipes.com/project/california-hues/')
        # A build with color-chrome: only the grain size, which the camera's GRAIN EFFECT lacks, is flagged.
        doc, mapped = ir.build(recipes[0], page, camera='X-E3', mods=ir.parse_mods('color-chrome'))
        self.assertNotIn('needs the', doc['description'])
        self.assertEqual(doc['description'].count('not applied'), 1)
        # A build without them: each field is named; the values stay in the file for a build that has them.
        doc, mapped = ir.build(recipes[0], page, camera='X-E3', mods=ir.parse_mods('clarity'))
        self.assertIn('Grain size Large not applied: GRAIN EFFECT on X-Processor Pro has no size', mapped.extras)
        self.assertIn('Color Chrome FX Blue not applied: this build has no color-chrome mod', mapped.extras)
        self.assertEqual((doc['grain']['size'], doc['color_chrome_fx_blue']), ('large', 'weak'))
        self.assertEqual(ir.parse_mods(None), None)
        # tone-steps on the card: half steps stay (recipes/xpp/catalog.c tone_tenths()).
        doc, mapped = ir.build(recipes[0], page, camera='X-E3', mods=ir.parse_mods('tone-steps'))
        self.assertEqual(doc['shadow'], 1.5)
        self.assertNotIn('Shadow +1.5 -> +2', mapped.notes)
        ir.check({'film_simulation': 'Provia', 'highlight': -1.5}, ir.XPP, frozenset({'tone-steps'}))
        with self.assertRaises(ir.RecipeError):
            ir.check({'film_simulation': 'Provia', 'highlight': -1.5}, ir.XPP)
        self.assertEqual(ir.parse_mods('Clarity color-chrome,'), frozenset({'clarity', 'color-chrome'}))
        self.assertIs(ir.profile_for('X-E2'), ir.EXR2)

    def test_x_processor_pro_card_folder(self):
        with tempfile.TemporaryDirectory() as tmp:
            card = Path(tmp)
            source = card/'page.html'
            source.write_text(CARDS, encoding='utf-8')
            stdout, stderr = io.StringIO(), io.StringIO()
            with redirect_stdout(stdout), redirect_stderr(stderr):
                code = ir.main(['--text', str(source), '--card', str(card), '--camera', 'X-E3'])
            self.assertEqual(code, 0, stderr.getvalue())
            files = list((card/'FUJIMOD'/'CSETTING').glob('*.JSN'))
            self.assertEqual(len(files), 1)
            self.assertFalse((card/'FUJIMOD'/'RECIPES').exists())
            jsonschema.validate(json.loads(files[0].read_text(encoding='ascii')), SCHEMA)
            self.assertEqual(ir.card_recipes_dir(card/'FUJIMOD'/'CSETTING'), card/'FUJIMOD'/'CSETTING')

    def test_short_names(self):
        taken = set()
        self.assertEqual(ir.short_name('Kodak Portra 400', taken), 'KODAK400')
        self.assertEqual(ir.short_name('Yakisugi', taken), 'YAKISUGI')
        taken.add('YAKISUGI')
        self.assertEqual(ir.short_name('Yakisugi', taken), 'YAKISUG1')
        self.assertEqual(ir.short_name("Reggie's Portra", set()), 'REGGIESP')

    def test_command_line_writes_card_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp)/'page.html'
            source.write_text(TWO, encoding='utf-8')
            out = Path(tmp)/'FUJIMOD'/'RECIPES'
            stdout, stderr = io.StringIO(), io.StringIO()
            with redirect_stdout(stdout), redirect_stderr(stderr):
                code = ir.main(['--text', str(source), '--source-url', 'https://example.com/two/', '-o', str(out),
                                '--protected'])
            self.assertEqual(code, 0, stderr.getvalue())
            files = sorted(out.glob('*.JSN'))
            self.assertEqual(len(files), 2)
            names = set()
            for path in files:
                self.assertRegex(path.name, r'^[A-Z0-9_]{1,8}\.JSN$')
                doc = json.loads(path.read_text(encoding='ascii'))
                jsonschema.validate(doc, SCHEMA)
                self.assertIs(doc['protected'], True)
                names.add(doc['name'])
            self.assertEqual(names, {'First Film Simulation Recipes (Classic Chrome)',
                                     'First Film Simulation Recipes (Acros Red)'})
            stderr = io.StringIO()
            with redirect_stdout(io.StringIO()), redirect_stderr(stderr):
                # Importing again never overwrites without --force.
                self.assertEqual(ir.main(['--text', str(source), '-o', str(out), '--pick', '1']), 1)
                self.assertIn('exists (use --force)', stderr.getvalue())
                self.assertEqual(ir.main(['--text', str(source), '-o', str(out), '--pick', '1', '--force']), 0)
                # --strict refuses the Acros recipe, which needs approximations.
                self.assertEqual(ir.main(['--text', str(source), '-o', str(out), '--pick', '2', '--strict',
                                          '--force']), 1)
            self.assertEqual(len(list(out.glob('*.JSN'))), 2)


    def test_convert_and_save_to_a_card(self):
        with tempfile.TemporaryDirectory() as tmp:
            card = Path(tmp)
            (card/'FUJIMOD'/'CSETTING').mkdir(parents=True)
            (card/'FUJIMOD'/'CSETTING'/'MINE.JSN').write_text('{}')
            out = ir.card_recipes_dir(card)
            self.assertEqual(out, card/'FUJIMOD'/'RECIPES')
            self.assertEqual(ir.card_recipes_dir(card/'FUJIMOD'), out)
            self.assertEqual(ir.card_recipes_dir(out), out)
            results = ir.convert('two', TWO, 'https://example.com/two/', ir.Options(pick=1))
            self.assertEqual([r.stem for r in results], ['FIRSTFIL'])
            path = ir.save(results[0], out)
            jsonschema.validate(json.loads(path.read_text(encoding='ascii')), SCHEMA)
            with self.assertRaises(FileExistsError):
                ir.save(results[0], out)
            ir.save(results[0], out, force=True)
            self.assertEqual(ir.catalog_count(out), 2)
            stdout, stderr = io.StringIO(), io.StringIO()
            source = card/'page.html'
            source.write_text(TABLE, encoding='utf-8')
            with redirect_stdout(stdout), redirect_stderr(stderr):
                self.assertEqual(ir.main(['--text', str(source), '--card', str(card)]), 0, stderr.getvalue())
            self.assertTrue((out/'YAKISUGI.JSN').exists())

    def test_convert_reports_errors_per_recipe(self):
        [nothing] = ir.convert('blank', '<p>No settings here.</p>')
        self.assertEqual(nothing.error, 'no recipe settings found')
        [strict] = ir.convert('two', TWO, options=ir.Options(pick=2, strict=True))
        self.assertTrue(strict.error.startswith('needs approximation: '))
        self.assertFalse(strict.stem)
        [bad_pick] = ir.convert('two', TWO, options=ir.Options(pick=3))
        self.assertIn('the page has 2 recipe(s)', bad_pick.error)

    def test_half_steps_carry_whole_steps_for_the_x_t3(self):
        doc, _ = self.build(CARDS)
        self.assertEqual((doc['highlight'], doc['shadow']), (-1, 1.5))
        self.assertEqual(doc['overrides'], {'xprocessor4': {'shadow': 2}})
        doc, _ = self.build(LINES)
        self.assertNotIn('overrides', doc)

    def test_refresh_keeps_name_credits_and_protection(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/'SEPIA.JSN'
            path.write_text(json.dumps({'protected': True, 'v': 1, 'name': 'Sepia (X-Trans II)', 'author': 'Curated Author',
                                        'source_url': 'https://example.com/sepia/', 'source_attribution': 'Site; X70 mapping',
                                        'film_simulation': 'Sepia', 'dynamic_range': 'dr200', 'highlight': 1,
                                        'description': 'Typical exposure compensation +1/3 (reader reply)'}))
            page = ('<p>Sepia<br />Dynamic Range: DR400<br />Highlight &amp; Shadow: +3<br />Sharpening: -2</p>'
                    '<p>Sepia<br />Dynamic Range DR200<br />Highlight &amp; Shadow: +2<br />Sharpening: -1</p>')
            result = ir.refresh(path, page)
            self.assertFalse(result.error)
            self.assertEqual(result.stem, 'SEPIA')
            doc = result.doc
            for key, value in (('protected', True), ('name', 'Sepia (X-Trans II)'), ('author', 'Curated Author'),
                               ('source_attribution', 'Site; X70 mapping'), ('dynamic_range', 'dr200'),
                               ('sharpness', -1)):
                self.assertEqual(doc[key], value, key)
            self.assertIn('Typical exposure compensation +1/3 (reader reply)', doc['description'])
            jsonschema.validate(doc, SCHEMA)
            # The result is a version 2 file, and refreshing that picks the same recipe.
            path.write_text(result.text)
            self.assertEqual(ir.refresh(path, page).doc, doc)
            self.assertEqual(ir.refresh(path, '<p>nothing</p>').error, 'no recipe found at https://example.com/sepia/')

    def test_window_input(self):
        try:
            spec = importlib.util.spec_from_file_location('recipes_import_recipe_gui', MOD/'import_recipe_gui.py')
            gui = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(gui)
        except ImportError as e:      # Python built without Tk
            self.skipTest(str(e))
        links = 'https://a.example/one\n\n https://b.example/two \n'
        self.assertEqual(gui.sources_from(links), [('https://a.example/one', None, 'https://a.example/one'),
                                                   ('https://b.example/two', None, 'https://b.example/two')])
        self.assertEqual(gui.sources_from(TEXT, 'https://c.example/'), [('https://c.example/', TEXT,
                                                                           'https://c.example/')])
        self.assertEqual(gui.sources_from('  \n'), [])


if __name__ == '__main__':
    unittest.main()
