"""RAW CONVERSION rows and picker step come from each body's located facts."""
import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError

LIB = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('raw_conversion_generate', LIB/'generate.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


class RawConversionGenerateTests(unittest.TestCase):
    def test_picker_step_is_the_located_halfword(self):
        # RAW_CONVERSION_PICKER_STEP: X70 1.10 +0x108, X100T 1.11 +0x11a, X20 1.03 +0x120.
        for firmware, (rows, step) in {'x70-110': (12, 0x108), 'x100t-111': (12, 0x11a),
                                       'x20-103': (11, 0x120)}.items():
            with self.subTest(firmware=firmware), tempfile.TemporaryDirectory() as directory:
                out = Path(directory)
                generator.generate(out, firmware)
                header = (out/'menu_raw_conversion_target.h').read_text()
                self.assertIn(f'#define RAW_CONVERSION_ROWS {rows}\n', header)
                self.assertIn(f'#define RAW_CONVERSION_VIEW_STEP_OFFSET {step:#x}u\n', header)

    def test_unlocated_picker_step_refuses(self):
        real = generator.StockInputs.fact

        def fact(stock, name):
            value = real(stock, name)
            if name == 'mod_layouts':
                value = dict(value, fields={k: v for k, v in value['fields'].items()
                                            if k != generator.PICKER_STEP})
            return value
        with patch.object(generator.StockInputs, 'fact', fact), tempfile.TemporaryDirectory() as directory:
            with self.assertRaisesRegex(StockInputError, 'RAW_CONVERSION_PICKER_STEP is not located'):
                generator.generate(Path(directory), 'x20-103')


if __name__ == '__main__':
    unittest.main()
