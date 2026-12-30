"""C fallback lifecycle and real stock missing-target/420b continuation.

Explicit item, lens-read, eligibility and unrelated reporting stubs isolate
the S1 blocks. Stock failure branch, memcpy, target-drive dispatch, 420b
packing and completion flag clearing execute in Rust FirmwareHarness. Queue
send captures a request; it does not simulate a physical motor completion.
"""
import json
import struct
import unittest

from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from decomp.mods.af.tests.af_test_config import is_af


class Fallback(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        directory = modtest.runtime('af')
        cls.manifest = json.loads((directory / 'manifest.json').read_text())
        cls.payloads = [(int(r['address'], 16), (directory / r['file']).read_bytes()) for r in cls.manifest['regions']]
        cls.patches = [(int(w['address'], 16), struct.pack('<I', int(w['new'], 16))) for w in cls.manifest["words"] if is_af(w["mod"])]
        cls.symbols = {s['name']: int(s['address'], 16) for s in cls.manifest['symbols']}

    def fixture(self):
        h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5'), ram_fixture=(), payloads=self.payloads, patches=self.patches)
        inputs = dict(position=100, frame=0, result_class=0, route=1)
        events = []
        h.stub(0xa08930, lambda ctx: events.append(('position', inputs['position'])) or inputs['position'] & 0xffffffff)
        h.stub(0xa08970, lambda ctx: events.append(('frame', inputs['frame'])) or inputs['frame'])
        h.stub(0x9eea7c, lambda ctx: events.append(('class', ctx.reg('r0'))) or inputs['result_class'])
        h.stub(0x1244f38, lambda ctx: events.append(('eligibility', ctx.reg('r0'))) or 0)
        h.stub(0x1244718, 0)
        h.stub(0x1244734, lambda ctx: inputs['route'])
        h.stub(0x1221d68, lambda ctx: events.append(('child27', ctx.reg('r1'))) or 1)
        h.stub(0x1221f7c, lambda ctx: events.append(('child28', ctx.reg('r1'))) or 1)
        return h, inputs, events

    def put(self, h, name, offset, value):
        h.replace_payload((self.symbols[name] & ~0x40000000) + offset, struct.pack('<i', value), reason='Explicit AF fallback input/config/state')

    def enable(self, h, enabled=1, target=0):
        self.put(h, 'af_effective', 16, enabled)
        self.put(h, 'af_effective', 60, target)

    def call(self, h, entry, *args):
        result = h.call(self.symbols.get(entry, entry), args, max_instructions=100000, record_stores=True)
        self.assertTrue(result['returned'], result)
        self.assertIsNone(result['failure'], result)
        return result

    def state(self, h):
        return struct.unpack('<15i', h.read(self.symbols['af_fallback'], 60))

    def finish(self, h, flags=(1, 1, 1), item=77):
        h.write(0x17975d0, struct.pack('<i', item))
        h.write(0x17975e8, struct.pack('<3i', *flags))
        self.call(h, 'FM_FocusExr2_pressEnding')
        self.assertEqual(h.read(0x17975e8, 12), bytes(12))

    def test_common_parent_capture_both_children_and_disabled_forwarding(self):
        h, inputs, events = self.fixture()
        self.enable(h)
        for route in (0, 1):
            inputs.update(position=-9 if route == 0 else 206, frame=route, route=route)
            events.clear()
            self.call(h, 0x122eea0, 0x103, 77)
            state = self.state(h)
            self.assertEqual(state[:6], (1, 77, 0, 1, inputs['position'], route))
            self.assertEqual(events, [('position', inputs['position']), ('frame', route), ('eligibility', 77), ('child27' if route else 'child28', 77)])
        before = self.state(h)
        self.enable(h, 0, 1)
        events.clear()
        self.call(h, 0x122eea0, 0x103, 77)
        self.assertEqual(self.state(h), before)
        self.assertEqual(events, [('eligibility', 77), ('child27', 77)])
        self.assertEqual(self.call(h, 'FM_FocusExr2_missed')['return_value'], inputs['position'])
        self.assertEqual(self.call(h, 'FM_FocusExr2_missReported')['return_value'], inputs['position'])
        self.finish(h)
        self.assertEqual(self.state(h), before)

    def test_last_good_only_completed_class_zero_locks_and_failure_history(self):
        h, inputs, _ = self.fixture()
        self.enable(h, target=1)
        self.call(h, 'FM_FocusExr2_pressStarting', 77)
        # No last-good yet: use pre-S1, not the current failed-scan position.
        inputs.update(position=500, frame=1)
        self.assertEqual(self.call(h, 'FM_FocusExr2_missed')['return_value'], 100)
        self.finish(h)
        self.assertEqual(self.state(h)[6], 0)
        inputs.update(position=206, frame=0)
        self.call(h, 'FM_FocusExr2_pressStarting', 77)
        inputs.update(position=83, frame=1, result_class=0)
        self.finish(h)
        self.assertEqual(self.state(h)[6:9], (1, 83, 1))
        self.assertEqual(self.state(h)[14], 1)

        self.finish(h)  # duplicate completion cannot add a lock
        self.assertEqual(self.state(h)[14], 1)
        for result_class, flags, item in ((1, (1,1,1), 77), (2, (1,1,1), 77), (0, (0,1,1), 77), (0, (1,0,1), 77), (0, (1,1,0), 77), (0, (1,1,1), 78)):
            self.call(h, 'FM_FocusExr2_pressStarting', 77)
            inputs.update(position=250, result_class=result_class)
            self.finish(h, flags, item)
            self.assertEqual(self.state(h)[6:9], (1, 83, 1))
            self.assertEqual(self.state(h)[14], 1)
        inputs.update(position=206, frame=0, result_class=0)
        self.call(h, 'FM_FocusExr2_pressStarting', 77)
        inputs.update(position=500, frame=0)
        self.assertEqual(self.call(h, 'FM_FocusExr2_missed')['return_value'], 83)
        self.assertEqual(self.call(h, 'FM_FocusExr2_missReported')['return_value'], 83)
        self.assertEqual(struct.unpack('<i', h.read(0x17975e4, 4))[0], 1)
        self.finish(h)  # deliberately stale class zero cannot turn failure into a good lock
        self.assertEqual(self.state(h)[6:9], (1, 83, 1))
        self.assertEqual(self.state(h)[14], 1)

        self.enable(h, target=0)
        inputs.update(position=206, frame=0)
        self.call(h, 'FM_FocusExr2_pressStarting', 77)
        inputs.update(position=500, frame=1)
        self.assertEqual(self.call(h, 'FM_FocusExr2_missed')['return_value'], 206)
        self.finish(h)
        self.assertEqual(self.state(h)[6:9], (1, 83, 1))

    def test_hyperfocal_miss_target(self):
        from decomp.mods.af.tests.test_pd_estimate import STOCK_LOWER, STOCK_UPPER, stock_adjust
        for how in ("menu", "target2"):
            h, inputs, _ = self.fixture()
            h.stub(0x9e4884, stock_adjust, label="Declared stock command/internal frame conversion")
            h.write(0x162db9c, struct.pack("<hh", STOCK_UPPER, STOCK_LOWER))
            if how == "menu":
                self.enable(h, 0, 0)
                h.replace_payload((self.symbols["af_menu"] & ~0x40000000) + 4, struct.pack("<i", 1), reason="AF MISS row")
            else:
                self.enable(h, 1, 2)
            inputs.update(position=500, frame=1)
            self.call(h, "FM_FocusExr2_pressStarting", 77)
            inputs.update(position=300, frame=1)
            # F2.8 default without a display: -119 + 267 * 20 * 280 / 100000 = -105
            self.assertEqual(self.call(h, "FM_FocusExr2_missed")["return_value"], -105 & 0xffffffff)
            self.assertEqual(struct.unpack("<i", h.read(0x17975e4, 4))[0], 1)
            self.finish(h)
        # Row off, fallback off: stock position, nothing recorded.
        h, inputs, _ = self.fixture()
        self.enable(h, 0, 0)
        self.call(h, "FM_FocusExr2_pressStarting", 77)
        inputs.update(position=300, frame=1)
        self.assertEqual(self.call(h, "FM_FocusExr2_missed")["return_value"], 300)
        self.assertEqual(self.state(h)[0], 0)

    def test_unprepared_and_invalid_saved_poses_keep_stock_position(self):
        h, inputs, _ = self.fixture()
        self.enable(h)
        before = self.state(h)
        self.assertEqual(self.call(h, 'FM_FocusExr2_missed')['return_value'], 100)
        self.assertEqual(self.state(h), before)
        for position, frame in ((0x7fff, 0), (100, 3)):
            inputs.update(position=position, frame=frame)
            self.call(h, 'FM_FocusExr2_pressStarting', 77)
            self.assertEqual(self.state(h)[3], 0)
            inputs.update(position=500, frame=1)
            self.assertEqual(self.call(h, 'FM_FocusExr2_missed')['return_value'], 500)
            self.assertEqual(self.call(h, 'FM_FocusExr2_missReported')['return_value'], 500)
            self.assertEqual(self.state(h)[9], 0)
            self.finish(h)
            self.assertEqual(self.state(h)[6], 0)

    def test_missing_target_reports_failure_and_stock_420b_continuation(self):
        h, inputs, _ = self.fixture()
        self.enable(h)
        inputs.update(position=-9, frame=0)
        self.call(h, 'FM_FocusExr2_pressStarting', 77)
        inputs.update(position=500, frame=1)
        reports, messages, classes = [], [], []
        h.stub(0x9ec654, 0)
        h.stub(0x123748c, lambda ctx: ctx.write(ctx.reg('r0'), struct.pack('<HHiii', 0x7fff, 0, 0, 0x80, 2)))
        h.stub(0x9eeac8, lambda ctx: classes.append((ctx.reg('r0'), ctx.reg('r1'))) or 0)
        h.stub(0x9eeda8, 0)
        h.stub(0x9eea20, lambda ctx: ctx.write(ctx.reg('r0'), bytes([0x5a])*520))
        h.stub(0x9eee5c, lambda ctx: reports.append(('target', ctx.read(ctx.reg('r1'), 16))) or 0)
        h.stub(0x9f3bb8, lambda ctx: ctx.write(ctx.reg('r1'), bytes([0x33])*40))
        h.stub(0x9f3bf0, lambda ctx: reports.append(('settings', ctx.read(ctx.reg('r1'), 40))) or 0)
        for address in (0x123b850, 0x123c050, 0x123ada8, 0x123abec, 0x9c64fc, 0x127e848):
            h.stub(address, 0, label='Explicit unrelated report/compensation/resource helper')
        h.stub(0x123a870, 2, label='Stock target-drive required')
        h.stub(0x9c19e0, 5, label='Explicit sending task')
        def dispatch(ctx):
            header = ctx.read(ctx.reg('r1'), 12)
            pointer = struct.unpack_from('<I', header, 8)[0]
            messages.append((ctx.reg('r0'), header, ctx.read(pointer, 28)))
            return 0
        h.stub(0x9c2d64, dispatch, label='Capture actual stock 420b message; no motor simulation')
        self.assertEqual(self.call(h, 0x1226844, 0, 77)['return_value'], 2)
        self.assertEqual(classes, [(77, 2)])
        self.assertEqual(struct.unpack('<h', h.read(0x17975d8, 2))[0], -9)
        self.assertEqual(struct.unpack('<i', h.read(0x17975e4, 4))[0], 0)
        target, settings = reports[0][1], reports[1][1]
        self.assertEqual(struct.unpack_from('<h', target)[0], -9)
        self.assertEqual(struct.unpack_from('<i', target, 8)[0], 0x80)
        self.assertEqual(struct.unpack_from('<i', settings, 4)[0], 2)
        self.assertEqual(struct.unpack_from('<h', settings, 8)[0], -9)
        self.assertEqual(struct.unpack_from('<i', settings, 16)[0], 0x80)
        self.assertEqual(struct.unpack_from('<i', settings, 24)[0], 0)
        self.assertEqual(len(messages), 1)
        queue, header, payload = messages[0]
        self.assertEqual(queue, 0x32)
        self.assertEqual(struct.unpack_from('<HBBI', header), (0x420b, 5, 0x32, 28))
        self.assertEqual(struct.unpack_from('<Ih', payload), (0x123a57c, -509))
        self.assertEqual(payload[8:12], h.read(0xb4c968, 4))
        self.assertEqual(struct.unpack_from('<4I', payload, 12), (1, 0, 0xb, 4))


if __name__ == '__main__':
    unittest.main()
