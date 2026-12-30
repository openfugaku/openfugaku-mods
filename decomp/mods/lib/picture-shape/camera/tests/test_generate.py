"""Shape callers use each body's native setting IDs."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock

LIB = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('shape_ids', LIB/'generate.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


class ShapeSettingIdsTests(unittest.TestCase):
    def test_checked_target_ids_differ_from_x70_ids(self):
        expected = {'x70-110': (399,230,569), 'xe2-411': (397,229,567),
                    'xe2s-111': (397,229,567), 'xt1-552': (390,230,547)}
        for firmware, (aspect, guideline, display) in expected.items():
            with self.subTest(firmware=firmware), tempfile.TemporaryDirectory() as directory:
                out = Path(directory)
                inputs = generator.generate(out, firmware)
                proof = json.loads((out/'shape_stock_ids.generated.json').read_text())
                self.assertEqual(proof['settings'], {
                    'UI_SETP_ASPECT': aspect, 'UI_SETP_OSD_FRAME': guideline,
                    'UI_SETP_LCD_CUSTOM_GUIDE': display})
                header = (out/'shape_stock_ids.generated.h').read_text()
                self.assertIn(f'SHAPE_NATIVE_ASPECT_SETTING {aspect:#x}u', header)
                self.assertIn(f'SHAPE_NATIVE_GUIDELINE_SETTING {guideline:#x}u', header)
                self.assertIn(f'SHAPE_NATIVE_GUIDELINE_DISPLAY_SETTING {display:#x}u', header)
                self.assertNotIn('PIXEL_SETTING', header)
                self.assertNotIn('MOVIE_PIXEL_MODE', header)
                self.assertNotIn('GPS_SET', header)
                self.assertNotIn('UNDERWATER', header)
                self.assertTrue(any(path.endswith(('/facts.json', '/facts.generated.json')) for path in inputs))

    def test_missing_and_ambiguous_names_refuse_generation(self):
        for names in ({'UI_SETP_OSD_FRAME': 229},
                      {'UI_SETP_ASPECT': 397, 'UI_SETP_OSD_FRAME': 229, 'UI_SETP_OTHER': 397}):
            with self.subTest(names=names):
                firmware = Mock()
                firmware.fact.return_value = names
                with self.assertRaises(generator.StockInputError):
                    generator.setting_ids(firmware)

    def test_xe3_shape_settings_use_the_selected_target(self):
        targets = generator.ROOT / 'decomp/mods/targets/xe3-132'
        for selector in (1, 2):
            path = targets / f'device-{selector}/xe3-132.json'
            target = json.loads(path.read_text())
            with self.subTest(selector=selector), tempfile.TemporaryDirectory() as directory:
                out = Path(directory)
                inputs = generator.generate(out, 'xe3-132', target=target)
                proof = json.loads((out/'shape_stock_ids.generated.json').read_text())
                self.assertEqual(proof['settings'], {
                    'UI_SETP_ASPECT': 0x202, 'UI_SETP_OSD_FRAME': 0x128,
                    'UI_SETP_LCD_CUSTOM_GUIDE': 0x2d9})
                self.assertIn(str(path.relative_to(generator.ROOT)), inputs)
                with self.assertRaises(generator.StockInputError):
                    generator.generate(out, 'xe3-132', target={**target, 'device_selector': 3 - selector})


if __name__ == '__main__':
    unittest.main()
