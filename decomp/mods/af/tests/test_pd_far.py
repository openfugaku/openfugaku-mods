"""Built C pd_far_correction and scan_limit on explicit stock S1 RAM.

The stock decision (0124acf4) and plan builder (01284704) are stubbed; the
fixture writes their published state. Offsets: s54_s1_hybrid_state 0162dacc
(stock.h), s54_contrast_scan_plan_work 015bd36c.
"""
import json
import struct
import unittest
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from decomp.mods.af.tests.af_test_config import ALL_OFF, set_fields
from decomp.mods.af.tests.test_pd_estimate import STOCK_LOWER, STOCK_UPPER, stock_adjust

AREA_CLASS, LIMITS, DRIVE, DIRECTION = 0x162db68, 0x162db9c, 0x162dba4, 0x162dba8
COUNT, OUTCOME, ORIGIN, ORIGIN_DIRECTION = 0x162dbac, 0x162dff4, 0x162e132, 0x162e134
QUALITY, RETURNED = 0x162fd48, 0x162fd4c
PLAN_STATUS, PLAN_RANGE = 0x15bd374, 0x15bd37c


class PdFar(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        directory = modtest.runtime('af')
        cls.manifest = json.loads((directory / 'manifest.json').read_text())
        cls.payloads = [(int(r['address'], 16), (directory / r['file']).read_bytes()) for r in cls.manifest['regions']]
        cls.symbols = {s['name']: int(s['address'], 16) for s in cls.manifest['symbols']}

    def harness(self, **config):
        h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5'),
                            ram_fixture=(), payloads=self.payloads)
        h.stub(0x124acf4, 0)
        h.stub(0x1284704, 73)
        h.stub(0x9e4884, stock_adjust, label='Declared stock command/internal frame conversion')
        set_fields(h, self.manifest, 'af_effective', dict(ALL_OFF, **config))
        return h

    def decide(self, h, *, origin=500, returned=-104, outcome=0, quality=0, area=0, direction=2,
               limits=(STOCK_UPPER, STOCK_LOWER)):
        h.write(AREA_CLASS, struct.pack('<i', area))
        h.write(LIMITS, struct.pack('<hh', *limits))
        h.write(DRIVE, struct.pack('<hxxi', 321, 8))
        h.write(COUNT, b'\x01')
        h.write(OUTCOME, struct.pack('<i', outcome))
        h.write(ORIGIN, struct.pack('<hi', origin, direction))
        h.write(QUALITY, struct.pack('<i', quality))
        h.write(RETURNED, struct.pack('<h', returned))
        result = h.call(self.symbols['x70_af_decide'], (), max_instructions=100000)
        self.assertTrue(result['returned'], result)
        drive, approach = struct.unpack('<hxxi', h.read(DRIVE, 8))
        return struct.unpack('<i', h.read(OUTCOME, 4))[0], drive, approach

    def test_disabled_and_ineligible_decisions_keep_stock(self):
        h = self.harness()
        self.assertEqual(self.decide(h), (0, 321, 8))
        h = self.harness(pd_far_correction=1)
        for case in (dict(outcome=1), dict(outcome=4), dict(quality=1), dict(quality=2),
                     dict(area=2), dict(returned=500 - 250)):
            with self.subTest(**case):
                self.assertEqual(self.decide(h, **case), (case.get('outcome', 0), 321, 8))

    def test_scales_only_the_move_beyond_the_threshold(self):
        h = self.harness(pd_far_correction=1)
        # err -604: 250 + 354*600/1000 = 462 -> 500 - 462 = 38.
        self.assertEqual(self.decide(h), (0, 38, 2))
        # Positive direction: err +400 -> 250 + 90 = 340.
        self.assertEqual(self.decide(h, origin=-100, returned=300), (0, 240, 2))
        h = self.harness(pd_far_correction=1, pd_far_gain=1500, pd_far_threshold=100)
        # Lengthening is allowed: err +300 -> 100 + 300 = 400.
        self.assertEqual(self.decide(h, origin=-100, returned=200), (0, 300, 2))

    def test_frame_conversion_matches_the_stock_error(self):
        h = self.harness(pd_far_correction=1)
        # Direction 0: internal origin 500 - 21 = 479; err -583 -> 250 + 199 = 449.
        self.assertEqual(self.decide(h, direction=0), (0, 51, 0))

    def test_target_is_bounded_and_no_op_moves_are_declined(self):
        h = self.harness(pd_far_correction=1, pd_far_gain=2000, pd_far_threshold=50)
        # err -604 -> 50 + 1108 = 1158 -> -658, clamped to the lower limit -100.
        self.assertEqual(self.decide(h, limits=(900, -100)), (0, -100, 2))
        # Origin already at the limit: the bounded move is zero, stock keeps its target.
        self.assertEqual(self.decide(h, origin=-100, returned=-1000, limits=(900, -100)), (0, 321, 8))

    def test_scan_limit_clamps_only_the_near_end(self):
        h = self.harness(scan_limit=1, scan_near_limit_pulses=206)
        cases = {(0, -110, 990): (-110, 206), (0, 990, -110): (206, -110), (0, -110, 150): (-110, 150),
                 (0, 300, 990): (300, 990), (3, -110, 990): (-110, 990), (0, 206, 990): (206, 990)}
        for (status, start, end), expected in cases.items():
            with self.subTest(status=status, start=start, end=end):
                h.write(PLAN_STATUS, struct.pack('<I', status))
                h.write(PLAN_RANGE, struct.pack('<hh', start, end))
                result = h.call(self.symbols['FM_FocusExr2_scanPlan'], (123, 456), max_instructions=100000)
                self.assertTrue(result['returned'], result)
                self.assertEqual(result['return_value'], 73)
                self.assertEqual(struct.unpack('<hh', h.read(PLAN_RANGE, 4)), expected)
        h = self.harness()
        h.write(PLAN_STATUS, struct.pack('<I', 0))
        h.write(PLAN_RANGE, struct.pack('<hh', -110, 990))
        h.call(self.symbols['FM_FocusExr2_scanPlan'], (123, 456), max_instructions=100000)
        self.assertEqual(struct.unpack('<hh', h.read(PLAN_RANGE, 4)), (-110, 990))

    def menu(self, h, range_=0, miss=0):
        base = self.symbols["af_menu"] & ~0x40000000
        h.replace_payload(base, struct.pack("<ii", range_, miss), reason="Explicit AF RANGE menu state")

    def plan(self, h, start, end, status=0):
        h.write(PLAN_STATUS, struct.pack("<I", status))
        h.write(PLAN_RANGE, struct.pack("<hh", start, end))
        result = h.call(self.symbols["FM_FocusExr2_scanPlan"], (123, 456), max_instructions=100000)
        self.assertTrue(result["returned"], result)
        return struct.unpack("<hh", h.read(PLAN_RANGE, 4))

    def press(self, h):
        result = h.call(self.symbols["af_range_press_begin"], (), max_instructions=1000)
        self.assertTrue(result["returned"], result)

    def test_range_row_clamps_first_plan_and_extends_on_fail(self):
        for value, limit in ((1, 206), (2, -26)):
            with self.subTest(range=value):
                h = self.harness()
                self.menu(h, value)
                self.press(h)
                self.assertEqual(self.plan(h, -110, 990), (-110, limit))
                # A later plan in the same press (stock retry after a miss) keeps the full range.
                self.assertEqual(self.plan(h, -110, 990), (-110, 990))
                self.press(h)
                self.assertEqual(self.plan(h, -110, 990), (-110, limit))
        h = self.harness()
        self.menu(h, 0)
        self.press(h)
        for _ in range(2):
            self.assertEqual(self.plan(h, -110, 990), (-110, 990))

    def test_range_row_holds_phase_drives_at_the_limit(self):
        h = self.harness()
        self.assertEqual(self.decide(h, origin=100), (0, 321, 8))
        self.menu(h, 1)
        self.assertEqual(self.decide(h, origin=100), (0, 206, 8))
        self.menu(h, 2)
        self.assertEqual(self.decide(h, origin=-100), (0, -26, 8))
        # Lens already nearer than the limit, or a target inside the range: stock.
        self.assertEqual(self.decide(h, origin=300), (0, 321, 8))
        self.menu(h, 0)
        self.assertEqual(self.decide(h, origin=100), (0, 321, 8))


if __name__ == '__main__':
    unittest.main()
