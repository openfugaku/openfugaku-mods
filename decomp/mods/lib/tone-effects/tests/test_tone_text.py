"""lib/tone-effects/text on the host: recipe text in, settings out, and back."""
import ctypes
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from decomp.mods.lib.tone_effects.tests.tone_host import Settings  # noqa: E402

TEXT = Path(__file__).resolve().parents[1] / 'text'
DEFAULTS = dict(vignette=0, rolloff=0, wc=0, mg=0, shadow=0, shadow_hue=4, highlight=0, highlight_hue=1, balance=0)


class ToneText(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.directory = tempfile.TemporaryDirectory()
        path = Path(cls.directory.name) / 'libtext.so'
        subprocess.run([os.environ.get('CC') or shutil.which('cc'), '-std=c11', '-Wall', '-Wextra', '-Werror', '-Os',
                        '-shared', '-fPIC', '-I', str(TEXT / 'include'), str(TEXT / 'tone_text.c'), '-o', str(path)],
                       check=True)
        cls.lib = ctypes.CDLL(str(path))

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def parse(self, *texts):
        s = Settings(**DEFAULTS)
        for text in texts:
            if not self.lib.x70_tone_text_parse(text.encode(), ctypes.byref(s)):
                return None
        return {name: getattr(s, name) for name, _ in Settings._fields_}

    def format(self, **values):
        s = Settings(**{**DEFAULTS, **values})
        effects, mono = ctypes.create_string_buffer(97), ctypes.create_string_buffer(41)
        self.lib.x70_tone_text_format(ctypes.byref(s), effects, 97, mono, 41)
        return effects.value.decode(), mono.value.decode()

    def test_empty_is_off(self):
        self.assertEqual(self.parse('', ''), DEFAULTS)
        self.assertEqual(self.format(), ('', ''))

    def test_fuji_monochromatic_color(self):
        for text in ('WC +2 MG -1', 'Monochromatic Color: WC +2, MG -1', 'wc+2 mg-1', 'Toning: WC +2 MG -1'):
            self.assertEqual(self.parse(text), dict(DEFAULTS, wc=2, mg=-1), text)
        self.assertEqual(self.parse('WC 0 MG +9'), dict(DEFAULTS, mg=9))
        self.assertIsNone(self.parse('WC +10'))

    def test_effects(self):
        got = self.parse('vignette strong, highlight rolloff weak, shadows blue weak, highlights yellow strong, balance -1')
        self.assertEqual(got, dict(DEFAULTS, vignette=3, rolloff=1, shadow=1, shadow_hue=5, highlight=2,
                                   highlight_hue=2, balance=-1))
        self.assertIsNone(self.parse('rolloff medium'), 'MEDIUM is the vignette\'s only')
        self.assertIsNone(self.parse('vignette loud'))
        self.assertIsNone(self.parse('sepia +3'))

    def test_round_trip(self):
        values = dict(vignette=2, rolloff=2, wc=-3, mg=4, shadow=2, shadow_hue=0, highlight=1, highlight_hue=7,
                      balance=2)
        effects, mono = self.format(**values)
        self.assertEqual(effects, 'vignette medium, rolloff strong, shadows red strong, highlights magenta weak, balance +2')
        self.assertEqual(mono, 'WC -3 MG +4')
        self.assertEqual(self.parse(mono, effects), dict(DEFAULTS, **values))


if __name__ == '__main__':
    unittest.main()
