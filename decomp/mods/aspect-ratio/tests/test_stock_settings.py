"""Aspect-ratio target assets require their own located native setting IDs."""
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import Mock

DIRECTORY = Path(__file__).resolve().parents[2]/'lib/menu-stock-choices/image-size-xt3'
spec = importlib.util.spec_from_file_location('aspect_ratio_stock_ids', DIRECTORY/'generate_stock_ids.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


class AspectRatioSettingIdsTests(unittest.TestCase):
    def test_generates_target_local_ids_for_all_aspect_ratio_settings(self):
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory)
            inputs = generator.generate(out, 'x70-110')
            proof = json.loads((out/'shape_aspect_ratio_stock_ids.generated.json').read_text())
            self.assertEqual(proof['settings'], {
                'UI_SETP_PIXEL': 395,
                'UI_SETP_MOVIE_PIXEL_MODE': 389,
                'UI_SETP_GPS_SET': 80,
                'UI_SETP_UNDERWATER': 185,
            })
            header = (out/'shape_aspect_ratio_stock_ids.generated.h').read_text()
            self.assertIn('SHAPE_ASPECT_RATIO_NATIVE_PIXEL_SETTING 0x18bu', header)
            self.assertIn('SHAPE_ASPECT_RATIO_NATIVE_MOVIE_PIXEL_MODE_SETTING 0x185u', header)
            self.assertIn('SHAPE_ASPECT_RATIO_NATIVE_GPS_SET_SETTING 0x50u', header)
            self.assertIn('SHAPE_ASPECT_RATIO_NATIVE_UNDERWATER_SETTING 0xb9u', header)
            self.assertTrue(any(path.endswith(('/facts.json', '/facts.generated.json')) for path in inputs))

    def test_missing_or_ambiguous_aspect_ratio_id_refuses_generation(self):
        complete = {
            'UI_SETP_PIXEL': 395,
            'UI_SETP_MOVIE_PIXEL_MODE': 389,
            'UI_SETP_GPS_SET': 80,
            'UI_SETP_UNDERWATER': 185,
        }
        for missing in generator.NAMES.values():
            names = {key: value for key, value in complete.items() if key != missing}
            firmware = Mock()
            firmware.fact.return_value = names
            with self.subTest(missing=missing), self.assertRaises(generator.StockInputError):
                generator.setting_ids(firmware)

        firmware = Mock()
        firmware.fact.return_value = {**complete, 'UI_SETP_OTHER': 395}
        with self.assertRaises(generator.StockInputError):
            generator.setting_ids(firmware)

    def test_xt1_missing_movie_mode_fails_the_aspect_ratio_asset_generator(self):
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory)/'out'
            receipt = Path(directory)/'inputs.json'
            target = generator.ROOT/'decomp/mods/targets/xt1-552.json'
            result = subprocess.run(
                [sys.executable, str(DIRECTORY/'generate_stock_ids.py'),
                 '--out', str(out), '--target', str(target), '--inputs', str(receipt)],
                cwd=DIRECTORY, capture_output=True, text=True, check=False)
            self.assertEqual(result.returncode, 78, result.stderr)
            self.assertEqual(json.loads(result.stderr), {
                'kind': 'target-input',
                'message': 'Aspect-ratio setting name is not located: UI_SETP_MOVIE_PIXEL_MODE',
            })
            self.assertFalse(receipt.exists())


if __name__ == '__main__':
    unittest.main()
