"""The XP4 presenter drives the selected body's generated scanner keys."""
from pathlib import Path
import importlib.util
import subprocess
import tempfile
import unittest

from decomp.tools import stock_fields
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

MOD = Path(__file__).resolve().parents[1]
ROOT = Path(__file__).resolve().parents[4]
FLAGS = ('-std=c11', '-Wall', '-Wextra', '-Werror', '-fPIC')

spec = importlib.util.spec_from_file_location('report_input_contract', MOD / 'input_contract.py')
contract = importlib.util.module_from_spec(spec)
spec.loader.exec_module(contract)


class ReportInputTargetTests(unittest.TestCase):
    def test_usb_connection_byte_follows_each_body(self):
        expected = {'x70-110': 0x1e0, 'xe2-411': 0x1d8, 'xe2s-111': 0x1d8, 'x30-103': 0x1d8,
                    'xt10-131': 0x1d8, 'x100t-111': 0x1d8, 'xt1-552': 0x234}
        found = {firmware: contract.usb_connected_offset(contract.StockInputs(firmware)) for firmware in expected}
        self.assertEqual(found, expected)
        self.assertIn(('usbcont_event_buffers', found['xe2s-111']), stock_fields.target_fact_fields('xe2s-111'))

    def test_presenter_uses_generated_keys_not_a_literal(self):
        source = (MOD / 'ui.c').read_text()
        self.assertIn('#include "report_keys.h"', source)
        self.assertIn('fm_report_key_action', source)
        self.assertNotIn('8251u', source)
        self.assertNotIn('#define KEY_DELETE', source)

    def test_xt30_delete_triggers_and_back_dismisses(self):
        # Not under MOD: a scratch directory in the source tree is a stray mod input.
        output = ROOT / 'out'
        output.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='report-input-', dir=output) as temporary:
            generated = Path(temporary) / 'generated'
            contract.generate(generated, 'xt30-201')
            header = (generated / 'report_input_target.h').read_text()
            self.assertIn('FUJIMOD_REPORT_PRIMARY_KEY 8250u', header)
            self.assertIn('FUJIMOD_REPORT_BACK_KEY 9u', header)
            objects = (
                HostObject(MOD / 'tests/report_keys_host.c', FLAGS,
                           (MOD, generated), optional_warnings=False),
            )
            executable = HostBuilder(ROOT, cc='cc').build_check(
                HostLink('report-keys-host', objects))
            subprocess.run([str(executable)], check=True)


if __name__ == '__main__':
    unittest.main()
