"""The X70 stock-preview backend is scoped to its verified cursor ABI."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[5]
LIB = ROOT / 'decomp/mods/lib/resources/settings-preview-x70'

from decomp.tools import mod as mod_builder
from tools import stock_facts


class X70SettingsPreviewTests(unittest.TestCase):
    def test_family_selection_and_cursor_abi_compile(self):
        library = mod_builder.load_lib('resources/settings-preview-x70')
        self.assertEqual(library['meta']['architectures'], ['arm32'])
        settings = mod_builder.load_lib('resources/settings')
        selected = [firmware for firmware, libraries in settings['meta']['target_libs'].items()
                    if 'resources/settings-preview-x70' in libraries]
        self.assertEqual(selected, ['x70-110', 'xe2-411', 'xe2s-111'])

        with tempfile.TemporaryDirectory(prefix='x70-settings-preview-') as temporary:
            subprocess.run([
                mod_builder.build.CC, '-marm', '-march=armv7-a',
                '-mfloat-abi=soft', '-std=gnu99', '-Wall', '-Wextra',
                '-Werror', '-I', str(stock_facts.include_roots()[1]), '-c', str(LIB / 'preview_context.c'), '-o',
                str(Path(temporary) / 'preview_context.o'),
            ], check=True, capture_output=True, text=True)


if __name__ == '__main__':
    unittest.main(verbosity=2)
