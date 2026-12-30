"""law.json, the X100VI update's tables, law.py and the generated header agree."""
from importlib import import_module
from pathlib import Path
import unittest

import numpy as np

HERE = Path(__file__).resolve().parent
from decomp.mods.lib.color_chrome import law as model  # noqa: E402


class LawTest(unittest.TestCase):
    def test_row_order_and_planes(self):
        """Sector order (RESULTS.md step 4) and header-triple normals (step 5)."""
        law = model.load()
        c = model.config(law, 2, 2)
        self.assertEqual(c.bounds, tuple(b * 64 for b in (47, 83, 156, 194, 286, 347)))
        # FX Blue rows 1, 2 replace Color Chrome in [347, 47) and [286, 347); row 0 stays Color Chrome.
        self.assertEqual(c.family, (0, 0, 0, 0, 1, 1))
        self.assertEqual(c.scale, (512,) * 6)
        self.assertEqual(c.planes, ((367, 176), (-720, 528), (600, -233), (0, 0), (0, 0), (0, 0)))
        self.assertEqual(c.nodes, 0)
        self.assertEqual(model.config(law, 1, 0).scale, (256,) * 6)
        self.assertEqual(model.config(law, 2, 0).scale, (512,) * 6)

    def test_the_node_law_is_the_firmware_numbers(self):
        law = model.load()
        c = model.config(law, 2, 2, working=True)
        decoded = law['decoded']['ordinary']['22']
        self.assertEqual((c.nodes, c.kappa, c.bounds), (1, (0, 0), tuple(b * 64 for b in law['decoded']['boundaries'])))
        self.assertEqual([x for cb, cr in c.planes for x in (-cr, -cb)], decoded['header'])
        self.assertEqual(c.family, (0, 1, 1, 0, 0, 0))          # the firmware's row order
        self.assertEqual(model.config(dict(law, assumed={}), 2, 2, working=True), c)       # it reads nothing fitted

    def test_the_node_law_fades_between_its_nodes(self):
        """FX BLUE STRONG on working codes of luma 120 and chroma 40: the largest plane at the node of its full row, a
        mix on the way to the next node, nothing at and past a node whose row is off."""
        law, chroma = model.load(), 40
        drop = lambda p: float(model.node_delta(law, 0, 2, 120, 128 + chroma * np.sin(np.radians(p)),
                                                128 + chroma * np.cos(np.radians(p))))
        self.assertAlmostEqual(drop(135), chroma * np.sqrt(2) * 600 / 1024, places=6)       # inside [83, 156], full rows
        full = lambda p: chroma * 600 * (np.sin(np.radians(p)) - np.cos(np.radians(p))) / 1024
        self.assertAlmostEqual(drop(175), full(175) * (194 - 175) / (194 - 156), places=6)
        self.assertEqual([drop(p) for p in (194, 230, 286, 330)], [0] * 4)
        steps = np.abs(np.diff([drop(p) for p in np.arange(0, 360, 0.25)]))
        self.assertLess(steps.max(), 0.4)                                                  # no jump at any hue

    def test_the_node_law_integer_model(self):
        law, rng = model.load(), np.random.default_rng(12)
        rgb = rng.integers(0, 256, (64, 512, 3)).astype(float)                  # colors of the RGB cube, equal lumas
        y = rgb @ [0.299, 0.587, 0.114]
        packed = np.stack([y, y, 128 + (rgb[..., 2] - y) / 1.772, 128 + (rgb[..., 0] - y) / 1.402], -1)
        packed = np.clip(np.rint(packed), 0, 255).astype(np.uint8)
        for effect, blue, reala in ((1, 0, False), (2, 0, False), (0, 2, False), (2, 2, False), (0, 0, True), (2, 2, True)):
            config = model.config(law, effect, blue, reala, working=True)
            table, shares, gates = model.tables(config)
            out = model.apply(packed, table, shares, gates)
            exact = packed[..., 0].astype(float) - out[..., 0]
            error = np.abs(exact - model.node_delta(law, effect, blue, packed[..., 0], packed[..., 2], packed[..., 3], reala))
            self.assertLess(error.mean(), 0.45, (effect, blue, reala))
            self.assertLess(error.max(), 3.0, (effect, blue, reala))

    def test_every_profile_is_a_scaled_weak_shape(self):
        _, profiles = model.derive(model.load())
        self.assertEqual(len(profiles), 17)
        self.assertEqual(profiles['reala_ace', '00'], [(0, 192), (1, 192), (1, 192), (0, 192), (0, 64), (0, 192)])
        self.assertEqual(profiles['ordinary', '02'][:3], [(1, 320), (1, 512), (1, 512)])

    def test_float_model_matches_the_integer_model(self):
        law = model.load()
        rng = np.random.default_rng(11)
        packed = rng.integers(0, 256, (64, 512, 4), dtype=np.uint8)
        for effect, blue, reala in ((1, 0, False), (2, 2, False), (0, 2, False), (0, 0, True)):
            out = model.apply(packed, *model.tables(model.config(law, effect, blue, reala)))
            for k in (0, 1):
                exact = packed[..., k].astype(float) - out[..., k]
                approx = model.float_delta(law, effect, blue, packed[..., k], packed[..., 2], packed[..., 3], reala)
                # Chroma and the gate input are quantized to 2 x 2 bins and the
                # drop to 8 bits in the tables. A bin that straddles a hue boundary
                # takes one row's value, so the rare worst case is several levels
                # at high chroma.
                error = np.abs(exact - approx)
                self.assertLess(error.mean(), 0.4, (effect, blue, reala))
                self.assertLess(np.percentile(error, 99), 2.0, (effect, blue, reala))
                self.assertLess((error > 3).mean(), 0.005, (effect, blue, reala))

    def test_fx_blue_drop_rounds_once(self):
        """FX Blue's row function is flat at 128, so an even D makes its drop D / 2 exactly: the float drop rounded
        once. Color Chrome's row function falls from x = 17, and its D keeps every value."""
        law = model.load()
        table, _, gates = model.tables(model.config(law, 1, 1))
        chrome, blue = table & 0xff, table >> 8
        self.assertTrue(blue.any() and not (blue & 1).any())
        self.assertTrue((chrome & 1).any())
        self.assertEqual(set(gates[model.BLUE][:160].tolist()), {128})
        low = np.zeros((1, 2, 4), np.uint8)
        low[..., :2], low[..., 2], low[..., 3] = 64, 129, 127            # one chroma code on the blue side
        out = model.apply(low, *model.tables(model.config(law, 0, 0, True)))
        drop = model.float_delta(law, 0, 0, 64.0, 129.5, 127.5, True)   # the table's bin center
        self.assertLess(float(drop), 0.5)
        self.assertEqual(out[0, 0, 0], 64)

    def test_off_and_neutral(self):
        law = model.load()
        self.assertIsNone(model.config(law, 0, 0))
        tables = model.tables(model.config(law, 2, 2))
        grays = np.zeros((1, 256, 4), np.uint8)
        grays[..., 0] = grays[..., 1] = np.arange(256)
        grays[..., 2:] = 128
        self.assertTrue(np.array_equal(model.apply(grays, *tables), grays))

    def test_family_overrides(self):
        """A family's films take its kappa; other films and the header's default law stay as they are."""
        generate = import_module('decomp.mods.lib.color-chrome.generate')
        law = model.load()
        family = dict(films=['CLASSIC CHROME', 'ETERNA'], kappa=dict(chrome=0.0003, blue=0.0009))
        trial = dict(law, assumed=dict(law['assumed'], families=[family]))
        self.assertEqual(model.config(trial, 2, 2, film='PROVIA'), model.config(law, 2, 2))
        self.assertNotEqual(model.config(trial, 2, 2, film='ETERNA'), model.config(law, 2, 2))
        self.assertEqual(model.config(trial, 2, 2, film='ETERNA').kappa, (5033, 15099))
        plain, text = generate.render(law), generate.render(trial)
        self.assertIn('#define X70_CHROME_FAMILIES 0', plain)
        self.assertNotIn('FAMILY_LAWS', plain)
        self.assertIn('#define X70_CHROME_FAMILIES 1', text)
        self.assertIn('#define X70_CHROME_FAMILY_FILMS {{13, 0}, {14, 0}}', text)
        self.assertEqual(plain.split('/* Per-film')[0], text.split('/* Per-film')[0])
        with self.assertRaises(ValueError):
            model.families(dict(law, assumed=dict(law['assumed'], families=[family, dict(family, films=['ETERNA'])])))

    def test_film_values_match_lib_films(self):
        # lib/films/generate.py reads the firmware registry on import: take
        # its literal constants from the source. The first five X100VI films
        # are enums FIRST + 0..4 (ENUM_ORDER starts 0, 1, 2, 3, 4).
        import ast
        source = (HERE.parents[1] / 'films/generate.py').read_text()
        constants = {node.targets[0].id: node.value for node in ast.parse(source).body
                     if isinstance(node, ast.Assign) and isinstance(node.targets[0], ast.Name)}
        literal = lambda name: ast.literal_eval(constants[name])
        self.assertEqual([ast.literal_eval(v) for v in constants['ENUM_ORDER'].elts[:5]], [0, 1, 2, 3, 4])
        films = type('films', (), dict(STOCK_SLUGS=literal('STOCK_SLUGS'), X100VI_SLUGS=literal('X100VI_SLUGS'),
                                        enum=staticmethod(lambda i: literal('FIRST') + i)))
        slugs = {'PROVIA': 'provia', 'ASTIA': 'astia', 'VELVIA': 'velvia', 'PRO Neg. Std': 'pro-neg-std',
                 'PRO Neg. Hi': 'pro-neg-hi', 'CLASSIC CHROME': 'classic-chrome', 'ETERNA': 'eterna',
                 'CLASSIC Neg.': 'classic-neg', 'ETERNA BLEACH BYPASS': 'bleach-bypass',
                 'NOSTALGIC Neg.': 'nostalgic-neg', 'REALA ACE': 'reala-ace'}
        stock = {slug: value for value, slug in films.STOCK_SLUGS.items()}
        for name, slug in slugs.items():
            want = stock[slug] if slug in stock else films.enum(films.X100VI_SLUGS.index(slug))
            self.assertEqual(model.FILM_VALUE[name], want, name)


if __name__ == '__main__':
    unittest.main()
