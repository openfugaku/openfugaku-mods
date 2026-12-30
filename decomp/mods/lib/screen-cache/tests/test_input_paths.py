"""Input receipts retain workspace paths through snapshot dependency links."""
import hashlib
import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

GENERATOR = Path(__file__).resolve().parents[1] / 'generate.py'
spec = importlib.util.spec_from_file_location('screen_cache_generator', GENERATOR)
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


class InputPaths(unittest.TestCase):
    def test_linked_snapshot_input_and_outside_path(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / 'snapshot'
            root.mkdir()
            original = Path(temporary) / 'original.bin'
            original.write_bytes(b'firmware input')
            (root / 'firmware').mkdir()
            (root / 'firmware' / 'boot.bin').symlink_to(original)
            with patch.object(generator, 'ROOT', root):
                inputs = {}
                generator._include(inputs, root / 'firmware' / 'boot.bin')
                self.assertEqual(inputs, {'firmware/boot.bin': hashlib.sha256(b'firmware input').hexdigest()})
                with self.assertRaisesRegex(generator.StockInputError, 'outside the workspace'):
                    generator._include(inputs, original)
                with self.assertRaisesRegex(generator.StockInputError, 'outside the workspace'):
                    generator._include(inputs, root / '..' / 'original.bin')


if __name__ == '__main__':
    unittest.main()
