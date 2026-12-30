"""The recipe comment text and its size limits, compiled on the host."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

LIB = Path(__file__).resolve().parents[1]


class Comment(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.directory = tempfile.TemporaryDirectory()
        executable = Path(cls.directory.name)/'comment'
        subprocess.run([os.environ.get('CC') or shutil.which('cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                        '-I', str(LIB/'include'), str(LIB/'comment.c'), str(LIB/'tests/driver.c'),
                        '-o', str(executable)], check=True)
        output = subprocess.run([str(executable)], capture_output=True, text=True, check=True).stdout
        cls.cases = {}
        cls.parsed = {}
        for line in output.splitlines():
            if line.startswith('parse_'):
                label, rest = line.split(' ', 1)
                cls.parsed[label] = rest
            else:
                label, length, prefix, tail, text = line.split(' ', 4)
                cls.cases[label] = (int(length), prefix, int(tail), text)

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def test_recipe_with_extras(self):
        length, prefix, tail, text = self.cases['full']
        self.assertEqual(text, "FujiMod Recipe: Reggie's Portra | Classic Chrome | DR400 WB Auto R+2 B-4 H-1 S+1 C+2 "
                               "Grain Weak/Small CC Strong Halation Weak")
        self.assertEqual((prefix, tail), ('ASCII', 0))
        self.assertEqual(length, 8 + len(text))

    def test_extras_that_are_off_stay_out(self):
        text = self.cases['full'][3]
        for word in ('FXB', 'DRP', 'NR', 'Sharp'):
            self.assertNotIn(word, text)

    def test_zero_steps_and_defaults_stay_out(self):
        self.assertEqual(self.cases['plain'][3], 'FujiMod Recipe: Custom | Provia | DR-Auto WB 5600K')

    def test_every_extra(self):
        self.assertEqual(self.cases['extras'][3],
                         'FujiMod Recipe: Custom | Provia | DR100 WB Fluorescent 2 Sharp+1 NR-2 Grain Strong/Large '
                         'CC Weak FXB Strong Halation Strong/Red/Large DRP Strong')

    def test_nothing_known_is_still_a_comment(self):
        self.assertEqual(self.cases['empty'][3], 'FujiMod Recipe: Custom')

    def test_film_is_separated_from_settings(self):
        self.assertEqual(self.cases['film_only'][3], 'FujiMod Recipe: My Look | MY FILM 400')
        self.assertEqual(self.cases['spaced_film'][3], 'FujiMod Recipe: Street | LEICA X | DR100 WB Auto')

    def test_edited_recipe_keeps_trailing_star(self):
        self.assertEqual(self.cases['edited_recipe'][3], 'FujiMod Recipe: Street* | LEICA X | DR100 WB Auto')
        self.assertEqual(self.cases['edited_custom'][3], 'FujiMod Recipe: Custom | LEICA X | DR100 WB Auto')
        length, _, _, text = self.cases['edited_long']
        self.assertLessEqual(length, 248)
        self.assertIn('...* | Velvia | ', text)

    def test_parse_comments(self):
        self.assertEqual(self.parsed['parse_full'], "1 0 0 1 [Reggie's Portra] [Classic Chrome]")
        self.assertEqual(self.parsed['parse_edited'], "1 0 1 1 [Street] [LEICA X]")
        self.assertEqual(self.parsed['parse_custom'], "1 1 0 1 [Custom] [Provia]")
        self.assertEqual(self.parsed['parse_film_only'], "1 0 0 1 [My Look] [MY FILM 400]")
        self.assertEqual(self.parsed['parse_settings_only'], "1 1 0 0 [Custom] []")
        self.assertEqual(self.parsed['parse_legacy'], "1 0 0 0 [Reggie's Portra] []")
        self.assertEqual(self.parsed['parse_blank'], "0 0 0 0 [] []")
        self.assertEqual(self.parsed['parse_other'], "0 0 0 0 [] []")

    def test_tone_tenths_preserve_sign_and_render_without_trailing_zero(self):
        self.assertEqual(self.cases['half_tones'][3], 'FujiMod Recipe: Custom | H+0.5 S-1.5 C+2')
        self.assertEqual(self.cases['small_negative_and_whole'][3], 'FujiMod Recipe: Custom | H-0.5 S+2')
        self.assertEqual(self.cases['absent_and_zero_tones'][3], 'FujiMod Recipe: Custom')

    def test_unknown_grain_size_omits_size_suffix(self):
        self.assertEqual(self.cases['unknown_grain_size'][3], 'FujiMod Recipe: Custom | Grain Weak')

    def test_size_limit_cuts_the_name_not_the_settings(self):
        length, prefix, tail, text = self.cases['long']
        self.assertLessEqual(length, 248)
        self.assertEqual(length, 8 + len(text))
        self.assertTrue(text.startswith('FujiMod Recipe: NNN'))
        self.assertIn('...', text)
        self.assertTrue(text.endswith('Halation Ultra/Neutral/Medium DRP Strong'), text)
        self.assertIn(' | Velvia | DR200 WB Daylight R+9 B-9 H+2 S-2 C-2 Sharp-2 NR+2 ', text)
        self.assertTrue(text.isascii())


if __name__ == '__main__':
    unittest.main()
