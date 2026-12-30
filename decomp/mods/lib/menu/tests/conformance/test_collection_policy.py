"""Visual failures collect; warnings continue; invalid execution and hangs stop."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest

HERE=Path(__file__).resolve().parent
from decomp.mods.lib.menu.tests.conformance.collection_policy import CaseDeadline,FailurePolicy,recorded_case_means
from decomp.mods.lib.menu.tests.conformance.fail_fast import GateDefect


class CollectionPolicyTests(unittest.TestCase):
    def test_every_visual_failure_collects_including_stock_and_repeated_signatures(self):
        policy=FailurePolicy()
        for kind in ('render','cursor','palette','wall-overrun','conformance'):
            for index in range(5):
                policy.observe(str(index),dict(passed=False,failure_kind=kind,error='same defect'),stock_control=True)

    def test_invalid_execution_always_stops(self):
        for kind in ('infrastructure','emulator','invariant','hang'):
            with self.subTest(kind=kind),self.assertRaises(GateDefect):
                FailurePolicy().observe('mod/card',dict(passed=False,failure_kind=kind))

    def test_warning_does_not_terminate_a_worker(self):
        with tempfile.TemporaryDirectory() as temporary:
            receipt=Path(temporary)/'wall.json'
            with CaseDeadline(.02,receipt,'stock/card',mean_seconds=.1) as deadline:
                time.sleep(.06)
            self.assertIsNotNone(deadline.warning)
            self.assertFalse(receipt.exists())
            self.assertEqual(len(list(receipt.parent.glob('wall-warning-*.json'))),1)

    def test_measured_hang_stops_at_five_times_mean_even_if_warning_is_later(self):
        with tempfile.TemporaryDirectory() as temporary:
            receipt=Path(temporary)/'wall.json'
            source=('import time;from collection_policy import CaseDeadline;'
                    'deadline=CaseDeadline(10,'+repr(str(receipt))+',"case",mean_seconds=.02);'
                    'deadline.__enter__();time.sleep(30)')
            # The limit includes starting Python, which can take seconds on a busy CI machine.
            result=subprocess.run([sys.executable,'-c',source],capture_output=True,text=True,
                                  env=dict(os.environ,PYTHONPATH=str(HERE)),timeout=60)
            self.assertEqual(result.returncode,87)
            data=json.loads(receipt.read_text());self.assertEqual(data['failure_kind'],'hang')
            self.assertAlmostEqual(data['hang_seconds'],.1)

    def test_means_reject_other_profiles_and_duplicate_cache_hits(self):
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary)
            for index,(identity,seconds,hit) in enumerate((('id',2,False),('id',4,False),('id',100,True),('other',200,False))):
                folder=root/str(index);folder.mkdir()
                (folder/'report.json').write_text(json.dumps(dict(checkpoint={'identity':identity,'profile':24},cases={'default/mod/card':dict(passed=True,seconds=seconds,cache_hit=hit)})))
            self.assertEqual(recorded_case_means(root,'id',24)['default/mod/card'],{'mean_seconds':3,'samples':2})


if __name__=='__main__':unittest.main()
