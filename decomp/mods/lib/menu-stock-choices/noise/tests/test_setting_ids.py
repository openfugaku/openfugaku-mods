"""NOISE REDUCTION uses the selected firmware's checked setting ID and stock rows."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock

MOD = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('noise_reduction_setting_ids', MOD/'generate.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


class NoiseReductionSettingIdTests(unittest.TestCase):
    def test_generated_setting_and_rows_match_x70_110(self):
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory)
            inputs = generator.generate(out, 'x70-110')
            proof = json.loads((out/'noise_reduction_setting.generated.json').read_text())
            self.assertEqual(proof['settings'], {'UI_SETP_NR': 0x175})
            self.assertEqual(proof['firmware_id'], 'x70-110')
            self.assertEqual(proof['menu_key'], 0x20)
            self.assertEqual(proof['children'], [4, 3, 2, 1, 0])
            header = (out/'noise_reduction_setting.generated.h').read_text()
            self.assertIn('NOISE_REDUCTION_SETTING 0x175u', header)
            self.assertIn('NOISE_REDUCTION_MENU_KEY 0x20u', header)
            self.assertTrue(any(path.endswith(('/facts.json', '/facts.generated.json')) for path in inputs))

    def test_missing_or_ambiguous_setting_id_refuses_generation(self):
        for names in ({}, {'UI_SETP_NR': 373, 'UI_SETP_QUALITY': 373}):
            with self.subTest(names=names):
                firmware = Mock()
                firmware.fact.return_value = names
                firmware.setting_names = {value: name for name, value in names.items()}
                with self.assertRaises(generator.StockInputError):
                    generator.setting_id(firmware)


if __name__ == '__main__':
    unittest.main()
