"""The X-T10 stock-preview backend compiles with its own cursor ABI."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[5]
LIB = ROOT / 'decomp/mods/lib/resources/settings-preview-xt10'

from decomp.tools import mod as mod_builder


class Xt10SettingsPreviewTests(unittest.TestCase):
    def test_xt10_selection_and_arm_compile(self):
        library = mod_builder.load_lib('resources/settings-preview-xt10')
        self.assertNotIn('targets', library['meta'])
        self.assertEqual(library['meta']['architectures'], ['arm32'])

        with tempfile.TemporaryDirectory(prefix='xt10-settings-preview-') as temporary:
            subprocess.run([
                mod_builder.build.CC, '-marm', '-march=armv7-a',
                '-mfloat-abi=soft', '-std=gnu99', '-Wall', '-Wextra',
                '-Werror', '-c', str(LIB / 'preview_context.c'), '-o',
                str(Path(temporary) / 'preview_context.o'),
            ], check=True, capture_output=True, text=True)


if __name__ == '__main__':
    unittest.main(verbosity=2)
