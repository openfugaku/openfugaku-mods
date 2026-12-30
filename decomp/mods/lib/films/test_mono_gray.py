"""The ACROS films are the X100VI's color pipeline with chroma 0: its matrix unchanged, the curve per channel, then
BT.601 luma, on this body's film stage (emulator/film_stage). Y = w601 . curve(M x), and no color."""
from pathlib import Path
import tempfile
import unittest

import numpy as np

from decomp.mods.lib.films import generate  # noqa: E402
from emulator import film_stage  # noqa: E402


class MonoGray(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        import json
        with tempfile.TemporaryDirectory() as out:
            generate.generate(Path(out), 'xe2s-111')
            profiles = json.loads((Path(out)/'film-provenance.json').read_text())['profiles']
        cls.mono = {p['source_enum']: p for p in profiles if 14 <= p.get('source_enum', 0) <= 17}
        cls.profiles = {p.get('source_enum'): p for p in profiles}

    def develop(self, p, w):
        words = film_stage.encode([p['matrix'][i:i + 3] for i in (0, 3, 6)], p['segments'], p['points'],
                                  [p['chroma'][i] for i in (0, 1, 3, 2)], p['bounds'],
                                  list(zip(p['corrections'], p['gains'])))
        for i in range(11):
            words[0x304 + 4*i] = 512 | 512 << 16
        return film_stage.develop(words, w)

    def test_each_film_is_bt601_luma_of_its_x100vi_matrix_through_the_curve_per_channel(self):
        rng = np.random.default_rng(7)
        w = rng.integers(0, 16384, (4000, 3))
        gray = np.repeat(rng.integers(0, 16384, (400, 1)), 3, 1)
        base = self.develop(self.mono[14], gray)[0]
        for enum, p in self.mono.items():
            self.assertEqual(p['matrix'], p['x100vi']['matrix'], p['name'])     # not one gray row repeated
            self.assertEqual(p['x100vi']['gain_mode'], 1, p['name'])
            y, cb, cr = self.develop(p, w)
            self.assertTrue(np.all(cb == 128) and np.all(cr == 128), p['name'])
            # A filter leaves a neutral where plain ACROS puts it (its rows sum to 1024 within rounding).
            self.assertLessEqual(np.abs(self.develop(p, gray)[0].astype(int) - base).max(), 2, p['name'])
        # The matrix acts before the curve and the luma after: a red input is lighter through the R filter and
        # darker through the G filter than through plain ACROS.
        red = np.array([[9000, 1500, 1200]])
        y = {enum: int(self.develop(p, red)[0][0]) for enum, p in self.mono.items()}
        self.assertGreater(y[15], y[16]); self.assertGreater(y[16], y[14]); self.assertGreater(y[14], y[17])
        # Luma is taken after a per-channel curve: two inputs with one Rec. 709 gray of the ACROS matrix differ.
        a, b = np.array([[12000, 2000, 2000]]), np.array([[2000, 4978, 2000]])
        self.assertNotEqual(int(self.develop(self.mono[14], a)[0][0]), int(self.develop(self.mono[14], b)[0][0]))

    def test_no_extra_color_luma_offset_is_folded_into_a_gray_films_curve(self):
        """The extra color stage acts on chroma only on a gray film; its luma offset is not in the curve."""
        for p in self.mono.values():
            self.assertIn('not applied', p['lost']['extended_color_bank0'], p['name'])
            # The fit reaches the curve alone: 45.9 u14 (the shadow map's corner at Y 15).
            self.assertLess(p['lost']['tone']['max_target_error_u14'], 60, p['name'])
            self.assertIn('composed into the tone curve', p['lost']['shadow_map'], p['name'])


    def test_no_film_folds_the_extended_color_stage(self):
        """Bank 8 scales chroma inside a hue window (x100vi-port-pipeline.md); folding it into NOSTALGIC
        Neg.'s luma bands cut chroma the other way, so its bands are the X100VI's own."""
        self.assertFalse(hasattr(generate, 'fold_gains'))
        index = generate.X100VI_SLUGS.index('nostalgic-neg')
        nostalgic = self.profiles[generate.X100VI_ENUMS[index]]
        self.assertEqual(nostalgic['gains'], [256, 285, 285, 285, 285])
        self.assertEqual(nostalgic['corrections'], [0, -150, -150, -150, -150])
        self.assertIn('not applied', nostalgic['lost']['extended_color_bank0'])


if __name__ == '__main__':
    unittest.main()
