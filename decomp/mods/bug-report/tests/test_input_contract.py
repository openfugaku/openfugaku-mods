"""Report shortcut inputs come from the selected physical scanner contract."""
from copy import deepcopy
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

MOD=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('report_input_contract',MOD/'input_contract.py')
contract=importlib.util.module_from_spec(spec);spec.loader.exec_module(contract)


class ReportInputContract(unittest.TestCase):
    def test_source_and_xe2_use_their_actual_rows_and_firmware(self):
        # The X-E2 and X-E2S delete button is cataloged as Fn2 (#3053), not
        # their top Fn7 button.
        for firmware,primary,row,back in [('x70-110',557,48,57),('xe2-411',557,20,9),('xe2s-111',557,20,9),
                                          ('xt3-511',8251,15,17),
                                          ('xt30-201',8250,80,64)]:
            with self.subTest(firmware=firmware),tempfile.TemporaryDirectory() as temporary:
                out=Path(temporary);contract.generate(out,firmware)
                report=json.loads((out/'report_input_target.json').read_text())
                self.assertEqual([(r['event'],r['row']) for r in report['chord']],[(primary,row),(9,back)])
                self.assertEqual(report['chord'][0]['control'],'fn2_button' if firmware.startswith('xe2') else 'delete_button')
                self.assertIn('report_firmware[]='+json.dumps(firmware), (out/'report_input_target.c').read_text())
                header=(out/'report_input_target.h').read_text()
                self.assertIn(f'FUJIMOD_REPORT_PRIMARY_RELEASE_KEY {primary+128}u',header)

    def test_xs10_holds_its_drive_delete_button_from_the_target(self):
        # The X-S10's delete button presses DRIVE in shooting, so no control has the stock
        # DELETE press; its target names the catalog control (delete_control), and BACK is
        # its DISP_B control, display_back_button.
        with tempfile.TemporaryDirectory() as temporary:
            out=Path(temporary);contract.generate(out,'xs10-311')
            report=json.loads((out/'report_input_target.json').read_text())
        self.assertEqual([(r['control'],r['event'],r['row']) for r in report['chord']],
                         [('drive_delete_button',17,18),('display_back_button',9,17)])

    def test_target_delete_control_must_be_a_catalog_control(self):
        from decomp.mods.lib.resources import stock_choice_inputs
        target=stock_choice_inputs.StockInputs('xs10-311').target
        with tempfile.TemporaryDirectory() as temporary,patch.object(
                stock_choice_inputs.StockInputs,'target',dict(target,delete_control='delete_button')):
            with self.assertRaisesRegex(contract.StockInputError,'delete_control must name a catalog control'):
                contract.generate(Path(temporary),'xs10-311')

    def test_wrong_catalog_table_hash_refuses(self):
        from tools.bringup import control_mod
        physical,ids=control_mod.documents('xe2-411');ids=deepcopy(ids);ids['scanner']['sha256']='0'*64
        with tempfile.TemporaryDirectory() as temporary,patch.object(control_mod,'documents',return_value=(physical,ids)):
            with self.assertRaisesRegex(contract.StockInputError,'scanner table differs'):
                contract.generate(Path(temporary),'xe2-411')

    def test_wrong_primary_row_cannot_select_an_exposure_dial(self):
        from tools.bringup import control_mod
        physical,ids=control_mod.documents('xe2-411');ids=deepcopy(ids)
        row,=[r for r in ids['inputs'] if r['target'].get('control_id')=='fn2_button'];row['scanner']['index']=61
        with tempfile.TemporaryDirectory() as temporary,patch.object(control_mod,'documents',return_value=(physical,ids)):
            with self.assertRaisesRegex(contract.StockInputError,'key, release group or repeat policy differs'):
                contract.generate(Path(temporary),'xe2-411')
