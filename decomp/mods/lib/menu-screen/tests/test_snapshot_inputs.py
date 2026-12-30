"""Mapped section receipts accept linked snapshot dependencies with checked bytes."""
import hashlib
import importlib.util
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('menu_screen_generator_snapshot', Path(__file__).resolve().parents[1] / 'generate.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


class SnapshotInputs(unittest.TestCase):
    def test_linked_metadata_uses_the_captured_workspace_path(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / 'snapshot'
            root.mkdir()
            dependency = Path(temporary) / 'mapped'
            dependency.mkdir()
            (dependency / 'manifest.json').write_text('{"sections": []}')
            (root / '.tools').symlink_to(dependency, target_is_directory=True)
            with patch.object(generator, 'ROOT', root):
                path, relative = generator._workspace_input(root / '.tools/manifest.json')
                self.assertEqual(relative, '.tools/manifest.json')
                self.assertEqual(path.read_text(), '{"sections": []}')
                with self.assertRaisesRegex(generator.StockInputError, 'outside the workspace'):
                    generator._workspace_input(root / '../mapped/manifest.json')

    def test_linked_section_requires_matching_hash_and_proof_bytes(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / 'snapshot'
            (root / 'firmware').mkdir(parents=True)
            original = Path(temporary) / 'section.bin'
            raw = b'firmware section'
            original.write_bytes(raw)
            (root / 'firmware' / 'section.bin').symlink_to(original)
            firmware = SimpleNamespace(firmware_id='test', spans=[(0x1000, raw)])
            section = dict(file='firmware/section.bin', size=len(raw), address=0x1000,
                           sha256=hashlib.sha256(raw).hexdigest())
            with patch.object(generator, 'ROOT', root):
                self.assertEqual(generator._mapped_section_input(firmware, section),
                                 ('firmware/section.bin', section['sha256']))
                with self.assertRaisesRegex(generator.StockInputError, 'outside the workspace'):
                    generator._mapped_section_input(firmware, {**section, 'file': '../section.bin'})
                with self.assertRaisesRegex(generator.StockInputError, 'hash differs'):
                    generator._mapped_section_input(firmware, {**section, 'sha256': '0' * 64})
                with self.assertRaisesRegex(generator.StockInputError, 'differs from proof bytes'):
                    generator._mapped_section_input(SimpleNamespace(firmware_id='test', spans=[(0x1000, b'wrong')]), section)


if __name__ == '__main__':
    unittest.main()
