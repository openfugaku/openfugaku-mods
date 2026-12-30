"""Reject mismatched engines and distinguish tracking from physical overshoot."""
import json
from pathlib import Path
import tempfile
import unittest

from decomp.mods.highlight_meter.tests.compare_exposure_feedback import demand_metrics,metrics,validate_design,validate_identity


class ComparisonTests(unittest.TestCase):
    def measure(self,values):
        frames=[dict(seconds=i,preview_light=2**v,exposure_ev=v,digital_gain_q10=1024,
            clip_fraction=0,sensor=dict(focus_shift_mm=0),af=dict(focus_mode=2,exposure_dispatch=2))
            for i,v in enumerate(values)]
        return metrics(dict(phase='step',seconds=len(values)-1,white_luminance=1),frames,
            dict(final_preview_ev=0,white_luminance=4),2)

    def test_monotone_tracking_settles_without_overshoot(self):
        row=self.measure([0,1,1.8,2,2,2,2])
        self.assertAlmostEqual(row['overshoot_ev'],0)
        self.assertEqual(row['settling_seconds'],3)
        self.assertAlmostEqual(row['tracking_error_ev'],0)

    def test_physical_overshoot_and_failure_to_settle_are_visible(self):
        row=self.measure([0,2.5,2,2,2,2,2.3])
        self.assertAlmostEqual(row['overshoot_ev'],.5)
        self.assertIsNone(row['settling_seconds'])
        row=self.measure([0,0,0,0,0,0,0])
        self.assertEqual(row['tracking_error_ev'],-2)
        self.assertEqual(row['target_error_ev'],-2)
        self.assertIsNone(row['settling_seconds'])

    def test_flat_biased_trace_fails_absolute_target_and_fast_step_gate(self):
        row=self.measure([0,1.7,1.7,1.7,1.7,1.7,1.7])
        self.assertEqual(row['late_preview_span_ev'],0)
        self.assertAlmostEqual(row['target_error_ev'],-.3)
        self.assertAlmostEqual(row['late_max_abs_error_ev'],.3)
        self.assertIsNone(row['settling_seconds'])

    def test_native_source_must_reach_independent_gr_target(self):
        rows=[dict(ticks=i*12_000_000,enabled=1,selected=1000,source_offset=980,
            reference_result=1000)for i in range(8)]
        result=demand_metrics(rows,0,7)
        self.assertEqual(result['command_minus_gr_mean_ev'],0)
        self.assertAlmostEqual(result['gr_minus_source_mean_ev'],.2)
        self.assertIsNone(result['native_source_settling_seconds'])
        self.assertEqual(result['command_settling_seconds'],0)

    def test_comparison_requires_identical_engine_profile_runner_and_firmware(self):
        with tempfile.TemporaryDirectory()as root:
            paths=[Path(root)/name for name in ('before','after')]
            identity=dict(firmware_sha256='f',runner_sha256='r',board_profile_sha256='p',emulator_extension_sha256='e')
            for index,path in enumerate(paths):
                path.mkdir();(path/'feedback.json').write_text(json.dumps(dict(identity=dict(identity,manifest_sha256=str(index)))))
            validate_identity(paths[:1],paths[1:])
            for key in identity:
                (paths[1]/'feedback.json').write_text(json.dumps(dict(identity=dict(identity,**{key:'different'}))))
                with self.assertRaisesRegex(ValueError,key):validate_identity(paths[:1],paths[1:])

    def test_reordered_scene_history_cannot_qualify_a_paired_comparison(self):
        with tempfile.TemporaryDirectory()as root:
            paths=[Path(root)/name for name in ('before','after')]
            receipt=dict(configuration=dict(focus_mode='S',pre_af='on',af_area='point',preserve_iso=False),
                scene=dict(seed=1,peak_x=64,crest_width=.18,window_base=.38,noise={},jitter='same'),
                phases=[dict(phase='multi',seconds=3,white_luminance=20000),dict(phase='highlight',seconds=8,white_luminance=20000)])
            for path in paths:
                path.mkdir();(path/'feedback.json').write_text(json.dumps(receipt))
            validate_design(paths[:1],paths[1:])
            receipt['phases'].reverse();(paths[1]/'feedback.json').write_text(json.dumps(receipt))
            with self.assertRaisesRegex(ValueError,'phase order'):validate_design(paths[:1],paths[1:])


if __name__=='__main__':unittest.main(verbosity=2)
