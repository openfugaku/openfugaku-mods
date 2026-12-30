"""Native menu staging, reachability and captions with explicit effect sinks.

Full input, persisted card data and badge pixels are checked by walkthroughs.
"""
import os
from pathlib import Path
import struct
import unittest

ROOT = Path(__file__).resolve().parents[4]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.walkthroughs.inventory import Inventory


class SnapMenuTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        directory = os.environ.get('X70_CONTROLS_TEST_BUILD')
        cls.build = Path(directory) if directory else modtest.runtime('snap-focus')
        cls.inventory = Inventory(cls.build)

    def setUp(self):
        self.f = NativeFixture(self.build, extra_sections=('overlay4a', 'overlay4b'),
                                max_instructions=100_000_000)
        self.s = {**self.inventory.camera_catalog.stock_symbols(), **self.inventory.symbols}
        self.requests = []
        for name in ('playback_post_event_41e9', 'playback_replay_command', 'snap_recompose', 'x70_menu_refresh', 'ui_sys_start_timer'):
            self.f.h.stub(self.s[name], lambda ctx: 0, label='Isolated menu redraw request sink')
        self.f.h.stub(self.s['FM_NativeSettingsRequestSave'],
            lambda ctx: self.requests.append(ctx.arg(0)) or 0,
            label='Isolated shared-file save request sink; card persistence belongs to walkthroughs')
        self.f.put(self.s['frame_policy'] + 0xce08, 3)
        self.f.put(self.s['ui_input_settings'] + 0x54, 0)
        self.node = self.call('x70_menu_item_node', self.s['snap_focus_distance_item'])
        self.setting = self.f.get(self.node + 8)

    def call(self, name, *args):
        return self.f.call(self.s[name], args)

    def configure(self, name, value):
        self.f.h.replace_payload(self.s[name], struct.pack('<i', value),
            reason='Explicit reachability window for native menu acceptance')

    def accept(self, option):
        cursor = self.s['menu_cursor']
        self.f.put(cursor, self.node)
        self.f.put(cursor + 8, option + 1)  # Hidden fallback precedes the public options.
        self.f.put(cursor + self.inventory.menu['cursor_active'], 1)
        self.call('ui_apply_setting', self.setting, option)
        self.f.call(0x1086a88, (0x11, self.f.get(self.node), 0x1f, self.setting))

    def children(self, table):
        nodes = []
        for index in range(256):
            key, child = struct.unpack('<2I', self.f.h.read(table + index * 8, 8))
            if key == 0x7ffffffe:
                return nodes
            nodes.append(child)
        self.fail('Unterminated menu')


    def text(self, resource):
        pointer = self.call('x70_resource_caption', resource, 1)
        return self.f.h.read(pointer, 32).split(b'\0')[0]

    def test_native_choice_captions_use_the_distance_labels(self):
        for index, expected in enumerate((b'OFF', b'0.3m', b'1m', b'1.5m', b'2m',
                                           b'2.5m', b'3.5m', b'5m', b'INF', b'HYPERFOCAL')):
            self.assertEqual(self.text(self.call('x70_menu_choice_resource', self.s['snap_focus_distance_item'], index)),
                             expected)



if __name__ == '__main__':
    unittest.main()
