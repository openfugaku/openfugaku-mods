"""JPEG Max uses the selected firmware's checked IMAGE QUALITY setting ID."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock

PROVIDER = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('jpeg_max_setting_ids', PROVIDER/'generate.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


class JPEGMaxSettingIdTests(unittest.TestCase):
    def test_generated_setting_id_matches_each_supported_firmware(self):
        for firmware_id, expected in (
                ('x70-110', 400), ('xe2-411', 398), ('xe2s-111', 398)):
            with self.subTest(firmware=firmware_id), tempfile.TemporaryDirectory() as directory:
                out = Path(directory)
                inputs = generator.generate(out, firmware_id)
                proof = json.loads((out/'jpeg_max_setting.generated.json').read_text())
                self.assertEqual(proof['settings'], {'UI_SETP_QUALITY': expected})
                self.assertEqual(proof['firmware_id'], firmware_id)
                header = (out/'jpeg_max_setting.generated.h').read_text()
                self.assertIn(f'JPEG_MAX_QUALITY_SETTING {expected:#x}u', header)
                self.assertTrue(any(path.endswith(('/facts.json', '/facts.generated.json')) for path in inputs))

    def test_missing_or_ambiguous_quality_id_refuses_generation(self):
        for names in ({}, {'UI_SETP_QUALITY': 398, 'UI_SETP_FUNC_SET': 398}):
            with self.subTest(names=names):
                firmware = Mock()
                firmware.fact.return_value = names
                firmware.setting_names = {value: name for name, value in names.items()}
                with self.assertRaises(generator.StockInputError):
                    generator.setting_id(firmware)

if __name__ == '__main__':
    unittest.main()
