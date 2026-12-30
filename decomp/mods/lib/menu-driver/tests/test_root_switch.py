"""lib/menu-driver's switch between stock's menu roots ends once stock shows
the destination root, wherever stock opened it.

Returning from SET-UP to the shooting menu, the X70's recording controller
settles without its menu (x70_menu_driver_body_rail_settling reads 2), and
CONFIRM reopens stock's menu at the shooting root itself, not on the
category rail (walkthrough focalized-ui/tab_navigation/swipe_roots, step "Swipe to
SHOOTING 5": stock's cursor at ui_shooting_menu_node, active, context 3).

The compiled driver runs in the emulator; stock's side is explicit stubs: the
body's readiness, key queue, cursor, context and route, and the UI-task and
scene-queue posts, whose callbacks the test runs as those queues would.
"""
from pathlib import Path
import struct
import unittest

LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source

FAILED, DONE, WAITING = 0xffffffff, 0, 1
CONFIRM, ASCEND, DESCEND, UP = 0, 1, 2, 3
SHOOTING, SETUP = 3, 5


class RootSwitchTests(unittest.TestCase):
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
        self.rail = self.h.alloc(0x24, data=bytes(0x24))
        self.root = self.h.alloc(0x24, data=bytes(0x14) + struct.pack('<I', self.rail) + bytes(0xc))
        self.setup = self.h.alloc(0x24, data=bytes(0x14) + struct.pack('<I', self.rail) + bytes(0xc))
        self.route = self.h.alloc(16, data=struct.pack('<4I', self.root, SHOOTING, 0, UP))
        self.node, self.active, self.context, self.row, self.settling = self.setup, 1, SETUP, 0, 0
        self.keys, self.posted = [], []

        def send(context):
            if not context.arg(1):
                self.keys.append(context.arg(0))
            return 0

        def post(context):
            self.posted.append(context.arg(0))
            return 0

        for name, handler, label in (
                ('x70_menu_driver_body_ready', lambda c: 1, 'Stock takes keys'),
                ('x70_menu_driver_body_send', send, "Stock's key queue, recorded"),
                ('x70_menu_driver_body_route', lambda c: self.route if c.arg(0) == self.root else 0,
                 'The route to the shooting root'),
                ('x70_menu_driver_body_node', lambda c: self.node, "Stock's cursor node"),
                ('x70_menu_driver_body_active', lambda c: self.active, "Stock's cursor is active"),
                ('x70_menu_driver_body_context', lambda c: self.context, "Stock's menu context"),
                ('x70_menu_driver_body_row', lambda c: self.row, "Stock's cursor row"),
                ('x70_menu_driver_body_rail_settling', lambda c: self.settling,
                 "The recording controller's settling, set by the test"),
                ('x70_menu_post', post, 'UI-task post; the test runs callbacks as the UI task'),
                ('x70_screen_overlay_post', post, 'Scene-queue post; run by the test')):
            self.h.stub(self.symbols[name], handler, label=label)
        self.call('fixture_install')

    def call(self, name, *args):
        result = self.h.call(self.symbols[name], args)
        self.assertIsNone(result['failure'])
        self.assertTrue(result['returned'])
        return result['return_value']

    def process_key(self):
        """Stock's menu queue, then its scene queue, take the key sent."""
        while self.posted:
            result = self.h.call(self.posted.pop(0), ())
            self.assertIsNone(result['failure'])

    def key_code(self, key):
        return self.call('x70_menu_driver_key_code', key)

    def test_confirm_that_reopens_stock_at_the_root_completes_the_switch(self):
        self.assertEqual(self.call('x70_menu_driver_switch_root', self.root), 0)
        self.assertEqual(self.call('x70_menu_driver_switch_step'), WAITING)
        self.assertEqual(self.keys, [self.key_code(ASCEND)])
        self.node, self.row = self.rail, 8
        self.process_key()
        self.assertEqual(self.call('x70_menu_driver_switch_step'), WAITING)
        self.assertEqual(self.keys[-1], self.key_code(UP))
        # The rail move crosses into the shooting context; the recording
        # controller comes back without its menu.
        self.context, self.row, self.active, self.settling = SHOOTING, 7, 0, 0
        self.process_key()
        self.assertEqual(self.call('x70_menu_driver_switch_step'), WAITING)
        self.active, self.settling = 1, 2
        self.assertEqual(self.call('x70_menu_driver_switch_step'), WAITING)
        self.assertEqual(self.keys[-1], self.key_code(CONFIRM))
        # Stock reopens its menu at the shooting root, not on the rail.
        self.node, self.row, self.settling = self.root, 0x1e, 0
        self.process_key()
        self.assertEqual(self.call('x70_menu_driver_switch_step'), DONE)
        self.assertEqual(self.call('x70_menu_driver_switching_root'), 0)

    def test_switch_through_the_rail_enters_the_root(self):
        self.assertEqual(self.call('x70_menu_driver_switch_root', self.root), 0)
        self.assertEqual(self.call('x70_menu_driver_switch_step'), WAITING)
        self.node, self.row, self.context = self.rail, 0, SHOOTING
        self.process_key()
        self.assertEqual(self.call('x70_menu_driver_switch_step'), WAITING)
        self.assertEqual(self.keys[-1], self.key_code(DESCEND))
        self.node = self.root
        self.process_key()
        self.assertEqual(self.call('x70_menu_driver_switch_step'), DONE)

    def test_switch_from_a_page_inside_a_root_climbs_to_the_rail(self):
        # Closing FUJIMOD SET-UP leaves stock on its page inside SET-UP
        # ("Open highlight metering"): the first ASCEND reaches SET-UP's list, not the rail.
        page = self.h.alloc(0x24, data=bytes(0x14) + struct.pack('<I', self.setup) + bytes(0xc))
        self.node = page
        self.assertEqual(self.call('x70_menu_driver_switch_root', self.root), 0)
        self.assertEqual(self.call('x70_menu_driver_switch_step'), WAITING)
        self.node = self.setup
        self.process_key()
        self.assertEqual(self.call('x70_menu_driver_switch_step'), WAITING)
        self.assertEqual(self.keys, [self.key_code(ASCEND)] * 2)
        self.node, self.row, self.context = self.rail, 0, SHOOTING
        self.process_key()
        self.assertEqual(self.call('x70_menu_driver_switch_step'), WAITING)
        self.assertEqual(self.keys[-1], self.key_code(DESCEND))
        self.node = self.root
        self.process_key()
        self.assertEqual(self.call('x70_menu_driver_switch_step'), DONE)


if __name__ == '__main__':
    unittest.main()
