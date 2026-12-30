"""lib/menu-driver holds every key until stock is ready to take it.

Stock drops keys that arrive while it is not ready (driver_body.h,
x70_menu_driver_body_ready). The compiled driver runs in the emulator; stock's
side is explicit stubs: the body's readiness, key queue and yield, and the
UI-task post (x70_menu_post), whose callbacks the test runs as the UI task
would.
"""
from pathlib import Path
import struct
import unittest

LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source

WAITING, DONE = 1, 0
CONFIRM, BACK, DOWN = 0, 5, 4


class ReadinessTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB/'tests/fixture')
        cls.manifest = modtest.load_manifest(cls.build)
        elf = modtest.mod.read_elf((cls.build/'mods.elf').read_bytes())
        cls.symbols = {name: entry['value'] for name, entry in elf['symbols'].items()}

    def setUp(self):
        payloads = [(int(r['address'], 0), (self.build/r['file']).read_bytes())
                    for r in self.manifest['regions']]
        self.h = FirmwareHarness(firmware=firmware_for_source(__file__),
                                 sections=('section4', 'section5', 'overlay48'),
                                 payloads=payloads, ram_fixture=())
        self.ready = False
        self.sent, self.posted, self.yields = [], [], 0

        def ready(context):
            return int(self.ready)

        def send(context):
            self.sent.append((context.arg(0), context.arg(1)))
            return 0

        def yield_(context):
            self.yields += 1

        def post(context):
            self.posted.append(context.arg(0))
            return 0

        for name, handler, label in (
                ('x70_menu_driver_body_ready', ready, 'Stock readiness, set by the test'),
                ('x70_menu_driver_body_send', send, "Stock's key queue, recorded"),
                ('x70_menu_driver_body_yield', yield_, 'Other tasks run; counted'),
                ('x70_menu_post', post, "UI-task post; the test runs callbacks as the UI task")):
            self.h.stub(self.symbols[name], handler, label=label)
        self.call('fixture_install')

    def call(self, name, *args):
        result = self.h.call(self.symbols[name], args)
        self.assertIsNone(result['failure'])
        self.assertTrue(result['returned'])
        return result['return_value']

    def run_posted(self):
        """Run the next callback the driver posted to the UI task."""
        callback = self.posted.pop(0)
        result = self.h.call(callback, ())
        self.assertIsNone(result['failure'])

    def wakes(self):
        return struct.unpack('<I', self.h.read(self.symbols['fixture_wakes'], 4))[0]

    def test_ready_key_goes_out_at_once(self):
        self.ready = True
        self.assertEqual(self.call('x70_menu_driver_send_key', BACK), 0)
        self.assertEqual(self.sent, [(9, 0), (9, 1)])
        self.assertEqual(self.posted, [])
        self.assertEqual(self.call('x70_menu_driver_busy'), 0)

    def test_key_is_held_until_stock_is_ready(self):
        self.assertEqual(self.call('x70_menu_driver_send_key', BACK), 0)
        self.assertEqual(self.sent, [])
        self.assertEqual(self.call('x70_menu_driver_busy'), 1)
        # Another key while one is held is refused, not reordered.
        self.assertEqual(self.call('x70_menu_driver_send_key', DOWN), 0xffffffff)
        for checks in range(1, 4):
            self.run_posted()
            self.assertEqual(self.sent, [])
            self.assertEqual(self.yields, checks)
            self.assertEqual(len(self.posted), 1)
        self.ready = True
        self.run_posted()
        self.assertEqual(self.sent, [(9, 0), (9, 1)])
        self.assertEqual(self.posted, [])
        self.assertEqual(self.call('x70_menu_driver_busy'), 0)
        self.assertEqual(self.wakes(), 1)

    def test_awaited_key_waits_for_readiness_then_its_barrier(self):
        self.assertEqual(self.call('x70_menu_driver_press', DOWN, 0), WAITING)
        self.run_posted()
        self.assertEqual(self.sent, [])
        self.assertEqual(self.call('x70_menu_driver_pressed'), WAITING)
        self.ready = True
        self.run_posted()
        self.assertEqual(self.sent, [(3, 0), (3, 1)])
        # The menu-queue barrier follows the key; it is still being processed.
        self.assertEqual(len(self.posted), 1)
        self.assertEqual(self.call('x70_menu_driver_pressed'), WAITING)
        self.assertEqual(self.wakes(), 0)

    def test_reset_drops_a_held_key(self):
        self.assertEqual(self.call('x70_menu_driver_send_key', CONFIRM), 0)
        self.call('x70_menu_driver_reset')
        self.assertEqual(self.call('x70_menu_driver_busy'), 0)
        self.ready = True
        self.run_posted()
        self.assertEqual(self.sent, [])
        self.assertEqual(self.posted, [])
        self.assertEqual(self.call('x70_menu_driver_failed'), 0)


if __name__ == '__main__':
    unittest.main()
