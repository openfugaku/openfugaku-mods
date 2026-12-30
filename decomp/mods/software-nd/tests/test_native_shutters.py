"""Planner sweep over the original X70 shutter lookups, without lookup stubs."""
from pathlib import Path
import unittest

from decomp.mods.software_nd.tests import test_planner as planner

ROOT = Path(__file__).resolve().parents[4]
from tools.emulator.prepare.harness import FirmwareHarness


class NativeShutterTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = planner.load_planner()
        cls.rows = []
        harness = FirmwareHarness(firmware='x70-110', sections=('section4', 'section5'),
                                  ram_fixture=(), fetch_guard=True)
        try:
            for step in range(13, 75):
                values = []
                for mode in (0, 1):
                    result = harness.call(0x9d1488, (step, mode), max_instructions=1000)
                    if not result['returned'] or result['failure']:
                        raise AssertionError(result)
                    value = result['return_value']
                    values.append(value if value < 0x80000000 else value - 0x100000000)
                cls.rows.append(planner.Shutter(step, *values))
        finally:
            harness.board.close()

    def test_every_native_duration_and_strength_within_es_range_has_a_plan(self):
        electronic = [row for row in self.rows if row.step >= 28]
        table = (planner.Shutter * len(electronic))(*electronic)
        checked = 0
        maximum_error = 0
        for row in self.rows:
            for stops in range(planner.CANDIDATES):
                with self.subTest(step=row.step, stops=stops):
                    exposure = planner.Exposure()
                    target = row.actual_tv + stops * 100
                    status = self.lib.software_nd_plan_shutter(table, len(table), row.actual_tv,
                                                               stops, 9, exposure)
                    if not electronic[0].actual_tv <= target <= electronic[-1].actual_tv:
                        self.assertEqual(status, -34)
                        self.assertEqual(bytes(exposure), bytes(planner.Exposure()))
                        continue
                    self.assertEqual(status, 0)
                    nearest = min(electronic, key=lambda item: abs(item.actual_tv - target))
                    self.assertEqual(exposure.step, nearest.step)
                    self.assertEqual(exposure.stops, stops)
                    self.assertEqual(exposure.aggregate_tv, nearest.actual_tv - stops * 100)
                    maximum_error = max(maximum_error, abs(exposure.quantization_error))
                    checked += 1
        self.assertGreater(checked, 200)
        self.assertEqual(maximum_error, 22)


if __name__ == '__main__':
    unittest.main()
