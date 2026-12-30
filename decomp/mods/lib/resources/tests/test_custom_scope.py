"""Custom-profile membership follows each body's complete stock copy list."""
import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

LIB = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('custom_scope', LIB/'settings/generate_scope.py')
scope = importlib.util.module_from_spec(spec)
spec.loader.exec_module(scope)
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError
from tools.bringup.locators.corpus import Corpus


class CustomScopeTests(unittest.TestCase):
    def test_native_repeated_copy_is_one_membership_case(self):
        for firmware in ('x70-110', 'xe2-411', 'xe2s-111'):
            with self.subTest(firmware=firmware):
                settings, proof = scope.inspect_scope(StockInputs(firmware))
                self.assertEqual(settings, sorted(set(settings)))
                self.assertEqual(len(proof['sha256']), 64)
                if firmware == 'x70-110':
                    self.assertEqual((len(settings), proof['copy_count']), (41, 41))
                    self.assertEqual(proof['repeated_settings'], [])
                    self.assertEqual(proof['selector_resets'], [0x297])
                else:
                    self.assertEqual((len(settings), proof['copy_count']), (22, 23))
                    self.assertEqual(proof['repeated_settings'], [0x198])
                    self.assertEqual(proof['selector_resets'], [0x294])
                with tempfile.TemporaryDirectory() as directory:
                    scope.generate(Path(directory), firmware)
                    output = (Path(directory)/'stock_choice_scope.generated.c').read_text()
                    self.assertEqual(output.count('    case '), len(settings))

    def test_unpaired_native_copy_is_refused(self):
        firmware = StockInputs('xe2-411')
        writer = firmware.symbol('ui_profile_setting_write')
        original = Corpus.dataflow
        changed = False

        def dataflow(view, address, size):
            nonlocal changed
            for ins, before, after in original(view, address, size):
                if not changed and ins.mnemonic == 'bl' and ins.operands[0].imm == writer:
                    before = dict(before)
                    value = before['r0']
                    before['r0'] = (value[0] + 1, *value[1:])
                    changed = True
                yield ins, before, after

        with patch.object(Corpus, 'dataflow', dataflow):
            with self.assertRaisesRegex(StockInputError, 'read/write lists differ'):
                scope.inspect_scope(firmware)
        self.assertTrue(changed)


if __name__ == '__main__':
    unittest.main()
