"""Built ARM recovery ownership/identity gates; explicit stock-result stubs.

Math equivalence is independently tested against the original donor bodies.
These cases exercise the new firmware control flow without simulating optics.
"""
import json
import struct
import unittest

from decomp.mods.lib.tests import modtest
from decomp.mods.af.tests.af_test_config import ALL_OFF, schema, set_fields
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source


class DonorRecovery(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.directory = modtest.runtime('af')
        cls.manifest = json.loads((cls.directory / 'manifest.json').read_bytes())
        cls.symbols = {s['name']: int(s['address'], 16) for s in cls.manifest['symbols']}
        cls.payloads = tuple((int(r['address'], 16), (cls.directory / r['file']).read_bytes())
                             for r in cls.manifest['regions'])

    def call(self, h, name, *args):
        result = h.call(self.symbols[name], args, max_instructions=250000,
                        record_stores=True, include_stack=True)
        self.assertTrue(result['returned'], result)
        self.assertFalse(result.get('failure'), result)
        return result

    def fixture(self, *, enabled=True, a1=False, anchor=False):
        h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5'),
                          ram_fixture=(), payloads=self.payloads, fetch_guard=True)
        set_fields(h, self.manifest, 'af_candidate', dict(ALL_OFF,
            xe2_focus=int(enabled), pd_estimate_recovery=int(a1),
            anchor_recovery=int(anchor)))
        self.assertEqual(self.call(h, 'af_setup', self.symbols['af_candidate'])['return_value'], 0)
        work = h.alloc(0xa60c0)
        area, completion, request = h.alloc(0x1d4), h.alloc(40), h.alloc(16)
        geometry = h.alloc(0x30)
        h.write(geometry, struct.pack('<iiB', 0, 6, 6))
        h.write(0x15f7c24, struct.pack('<4I', 0x1249a3c, 0, geometry, work + 0x60))
        h.write(0x162db70, struct.pack('<I', work))
        h.write(0x162e132, struct.pack('<h', 500))
        h.write(0x162e134, struct.pack('<i', 0))
        h.write(0x162db9c, struct.pack('<hh', 1000, -100))
        h.write(0x173d930, struct.pack('<I', 0x12345678))
        h.write(completion, struct.pack('<10I', 8, 0, 8, 41, 0, 0, 0, 0, 0, 0))
        h.stub(0x124acf4, 0, label='Explicit stock hybrid outcome in fixture')
        error = h.alloc(4)
        h.write(error, struct.pack('<I', 0x1234))
        h.stub(0xbd80c0, error, label='Explicit current stock runtime error cell')
        self.error_cell = error
        # Stock frame converter maps direction0 command to direction1 by -21.
        h.stub(0x9e4884, lambda c: (c.arg(0) - 21) if c.arg(1) == 0 else c.arg(0),
               label='Declared stock command-to-internal coordinate offset')
        h.stub(0x1347f5c, 0, label='Explicit stock group dispatch; the stock result is failing_result')
        self.call(h, 'FM_FocusExr2_measureStart', work + 0x60)
        return h, work, area, completion, request

    def capture(self, fixture, group=0):
        h, work, area, completion, request = fixture
        source = work + 0x60 + 0x2310 + group * 0xc00
        h.write(request, struct.pack('<4I', area, completion, 479, source))
        self.call(h, 'FM_FocusExr2_groupRead', 7, 0x134a20c, request, 16)
        return source

    def failing_result(self, h, count=1, state=2, outcome=4):
        h.write(0x162dbac, bytes([count]))
        h.write(0x162fd48, struct.pack('<I', state))
        h.write(0x162dff4, struct.pack('<I', outcome))

    def result_stub(self, h, values):
        calls = []
        def group(c):
            request = struct.unpack('<4I', c.read(c.arg(0), 16))
            base = request[3] + 0x24
            state, lines, flags, step = values[len(calls)]
            calls.append(request)
            c.write(base + 0xb30, struct.pack('<ii', state, step))
            c.write(base + 0xa94, struct.pack('<I', lines))
            c.write(base + 0xb20, struct.pack('<I', flags))
            c.write(0x173d930, struct.pack('<I', request[3]))
            c.write(self.error_cell, struct.pack('<I', 0x21))
            return 0
        h.stub(0x134a20c, group, label='Explicit shadow group state/lines/flags/relative-step fixture')
        return calls

    def diagnostics(self, h):
        return struct.unpack('<6I3i3I', h.read(self.symbols['af_donor'], 48))

    def test_disabled_and_non_s1_or_later_capture_remain_stock(self):
        for enabled, callback, count in [(False, 0x1249a3c, 0),
                                         (True, 0x1348064, 0), (True, 0x1249a3c, 1)]:
            with self.subTest(enabled=enabled, callback=callback, count=count):
                f = self.fixture(enabled=enabled)
                h, work, *_ = f
                h.write(0x15f7c24, struct.pack('<I', callback))
                h.write(0x162dbac, bytes([count]))
                self.call(h, 'FM_FocusExr2_measureStart', work + 0x60)
                self.capture(f)
                self.failing_result(h)
                calls = self.result_stub(h, [])
                self.call(h, 'x70_af_decide')
                self.assertEqual(calls, [])
                self.assertEqual(h.read(0x162dff4, 4), struct.pack('<I', 4))

    def test_raw_input_ownership_and_one_drive_then_stock_remeasurement(self):
        f = self.fixture(a1=True, anchor=True)
        h, work, area, _, _ = f
        source = work + 0x60 + 0x2310
        h.write(area, struct.pack('<I', 0x89abcdef))
        h.write(source + 0x24, struct.pack('<41I', *range(41)))
        h.write(source + 0x860, struct.pack('<8I', *range(101, 109)))
        original = h.read(source, 0xb90)
        self.capture(f)
        # Retire caller storage: the evaluated request must use private copies.
        h.write(area, bytes(0x1d4))
        self.failing_result(h)
        calls = self.result_stub(h, [(0, 3, 0, -100)])
        self.call(h, 'x70_af_decide')
        self.assertEqual(len(calls), 1)
        self.assertEqual(h.read(calls[0][0], 4), struct.pack('<I', 0x89abcdef))
        self.assertEqual(h.read(calls[0][3] + 0x24, 164), struct.pack('<41I', *range(41)))
        self.assertEqual(h.read(calls[0][3] + 0x860, 32), struct.pack('<8I', *range(101, 109)))
        self.assertEqual(h.read(source, 0xb90), original)
        self.assertEqual(h.read(0x173d930, 4), struct.pack('<I', 0x12345678))
        self.assertEqual(h.read(self.error_cell, 4), struct.pack('<I', 0x1234))
        self.assertEqual(h.read(0x162dff4, 4), bytes(4))
        self.assertEqual(h.read(0x162dba4, 2), struct.pack('<h', 400))
        self.assertEqual(h.read(0x162dba8, 4), bytes(4))
        self.assertEqual(h.read(0x162fd48, 4), struct.pack('<I', 2))
        self.assertEqual(self.diagnostics(h)[3:5], (1, 1))
        # Next begin cannot renew budget; neither A1 nor anchors may add a drive.
        self.failing_result(h, count=1)
        self.call(h, 'FM_FocusExr2_measureStart', work + 0x60 + 0x37510)
        self.failing_result(h, count=2)
        self.call(h, 'x70_af_decide')
        self.assertEqual(len(calls), 1)
        self.assertEqual(h.read(0x162dff4, 4), struct.pack('<I', 4))

    def test_b_only_is_measured_and_failed_a_can_fall_back_to_b(self):
        for groups, values in [([1], [(0, 2, 0, -30)]),
                               ([0, 1], [(2, 4, 0x40, -80), (0, 2, 0, -30)])]:
            f = self.fixture()
            h = f[0]
            for group in groups: self.capture(f, group)
            self.failing_result(h)
            calls = self.result_stub(h, values)
            self.call(h, 'x70_af_decide')
            self.assertEqual(len(calls), len(values))
            self.assertEqual(self.diagnostics(h)[5], 1)
            self.assertEqual(h.read(0x162dba4, 2), struct.pack('<h', 470))

    def test_valid_marginal_stale_identity_and_unmeasured_b_are_inert(self):
        for change in ('valid', 'marginal', 'origin', 'direction', 'work', 'no_capture',
                       'callback', 'category', 'mode', 'area_count', 'bank'):
            f = self.fixture()
            h, *_ = f
            if change != 'no_capture': self.capture(f)
            self.failing_result(h)
            if change in ('valid', 'marginal'):
                h.write(0x162fd48, struct.pack('<I', int(change == 'marginal')))
            elif change == 'origin': h.write(0x162e132, struct.pack('<h', 499))
            elif change == 'direction': h.write(0x162e134, struct.pack('<i', 1))
            elif change == 'work': h.write(0x162db70, struct.pack('<I', f[1] + 4))
            elif change == 'callback': h.write(0x15f7c24, struct.pack('<I', 0x1348064))
            elif change in ('category', 'mode', 'area_count'):
                geometry = struct.unpack('<I', h.read(0x15f7c24 + 8, 4))[0]
                offset, data = {'category': (0, struct.pack('<i', 1)),
                                'mode': (4, struct.pack('<i', 0)),
                                'area_count': (8, bytes([5]))}[change]
                h.write(geometry + offset, data)
            elif change == 'bank': h.write(0x15f7c24 + 12, struct.pack('<I', f[1] + 0x64))
            calls = self.result_stub(h, [])
            self.call(h, 'x70_af_decide')
            self.assertEqual(calls, [], change)
            self.assertEqual(h.read(0x162dff4, 4), struct.pack('<I', 4), change)

    def test_full_group_gates_and_internal_frame_bounds(self):
        for value, bounds, accepted in [((1, 4, 0, -100), (-100, 1000), False),
            ((0, 1, 0, -100), (-100, 1000), False),
            ((0, 4, 0x200, -100), (-100, 1000), False),
            ((0, 4, 0, 0), (-100, 1000), False),
            ((0, 4, 0, -500), (0, 1000), False),
            ((0, 4, 0, -500), (-21, 1000), True),
            ((0, 4, 0, 32767), (-32768, 32767), False)]:
            with self.subTest(value=value, bounds=bounds):
                f = self.fixture()
                h = f[0]
                self.capture(f)
                h.write(0x162db9c, struct.pack('<hh', bounds[1], bounds[0]))
                self.failing_result(h)
                calls = self.result_stub(h, [value])
                self.call(h, 'x70_af_decide')
                self.assertEqual(len(calls), 1)
                self.assertEqual(self.diagnostics(h)[3], int(accepted))
                self.assertEqual(h.read(0x162dff4, 4), struct.pack('<I', 0 if accepted else 4))

    def test_multi_frame_combination_rejected_atomically(self):
        f = self.fixture()
        h = f[0]
        old = h.read(self.symbols['af_effective'], 49 * 4)
        set_fields(h, self.manifest, 'af_candidate', {'multi_frame_pdaf': 1})
        self.assertEqual(self.call(h, 'af_setup', self.symbols['af_candidate'])['return_value'],
                         (-22) & 0xffffffff)
        self.assertEqual(h.read(self.symbols['af_error_key'], 4), struct.pack('<I', 49))
        self.assertEqual(h.read(self.symbols['af_effective'], 49 * 4), old)

    def test_unscoped_helpers_forward_original_stock_abi(self):
        h = self.fixture()[0]
        minimum_calls, quality_calls = [], []
        h.stub(0x13494d8, lambda c: minimum_calls.append(tuple(c.arg(i) for i in range(4))) or 0,
               label='Explicit original X70 minimum observer')
        h.stub(0x13496cc, lambda c: quality_calls.append(tuple(c.arg(i) for i in range(7))) or 2,
               label='Explicit original X70 quality observer')
        self.call(h, 'af_donor_minimum_hook', 100, 41, 1, 200)
        self.assertEqual(self.call(h, 'af_donor_quality_hook', 100, 200, 300, 400, 1, 41, 500)
                         ['return_value'], 2)
        self.assertEqual(minimum_calls, [(100, 41, 1, 200)])
        self.assertEqual(quality_calls, [(100, 200, 300, 400, 1, 41, 500)])


if __name__ == '__main__':
    unittest.main()
