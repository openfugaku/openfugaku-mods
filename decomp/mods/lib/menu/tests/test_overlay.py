"""Live-view overlay (x70_menu_overlay_open): draw and key routing outside
menus, keys passed to stock on -1, releases swallowed, and no effect while a
menu is active. Real lib/menu hooks in FirmwareHarness; no camera.
"""
import json
from hashlib import sha256
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests import shared_words
from tools.emulator.prepare.core_devices import system_timers
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source

CURSOR, ACTIVE = 0xc90900, 0xc90900 + 0x1368


class OverlayTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB/'tests/overlay-probe')
        cls.manifest = json.loads((cls.build/'manifest.json').read_text())
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def setUp(self):
        payloads = []
        for region in self.manifest['regions']:
            data = (self.build/region['file']).read_bytes()
            self.assertEqual(sha256(data).hexdigest(), region['sha256'])
            payloads.append((int(region['address'], 16), data))
        self.h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5', 'overlay48'),
            ram_fixture=((CURSOR, bytes(0x136c)),), payloads=payloads,
            patches=shared_words.patches(self.manifest['words'], ('kernel0', 'section4', 'section5', 'overlay48')))
        self.h.attach(system_timers())
        self.posts = []
        self.h.stub(0x103c528, 0, label='declared packet-read boundary; explicit raw packet')
        self.h.stub(0x10dfea4, lambda c: self.posts.append(c.arg(0)) or 0, label='declared asynchronous redraw queue')
        self.h.stub(self.symbols['overlay_draw_active_aux_text'], 0, label='declared unrelated active-aux boundary')
        self.h.write(0xcbd3e0, struct.pack('<I', 3))
        self.call('menu_input_boot')
        self.call('x70_menu_shooting_init')

    def call(self, name, *args):
        # Menu initialization registers settings from the entire shared build.
        limit = 20_000_000 if name in ('menu_input_boot', 'x70_menu_shooting_init') else 1_000_000
        result = self.h.call(self.symbols.get(name, name), args, max_instructions=limit)
        self.assertTrue(result['returned'], result.get('failure'))
        return result['return_value']

    def var(self, name):
        return int.from_bytes(self.h.read(self.symbols[name], 4), 'little')

    def key(self, code, phase=0):
        packet = self.h.alloc(16, data=struct.pack('<2I2HI', code, 0, phase, 0, 0))
        return self.call('x70_menu_read_event', packet), int.from_bytes(self.h.read(packet, 4), 'little')

    def test_routes_draw_and_keys_outside_menus(self):
        self.assertEqual(self.call('x70_menu_overlay_active'), 0)
        self.assertEqual(self.call('x70_menu_overlay_open', self.symbols['probe_overlay']), 0)
        self.assertEqual(self.call('x70_menu_overlay_active'), 1)
        self.call('x70_menu_overlay_aux')
        self.assertEqual(self.var('probe_draws'), 1)
        # A navigation key: taken, redraw requested, its release swallowed.
        posts = len(self.posts)
        self.assertEqual(self.key(2), (1, 2))
        self.assertEqual((self.var('probe_last_key'), self.var('probe_keys')), (2, 1))
        self.assertGreater(len(self.posts), posts)
        self.assertEqual(self.key(2, 0x80)[0], 1)
        self.assertEqual(self.var('probe_keys'), 1)
        # A code beyond 1-9 reaches the overlay; -1 passes it to stock unchanged.
        self.assertEqual(self.key(0x31), (0, 0x31))
        self.assertEqual(self.var('probe_last_key'), 0x31)
        self.assertEqual(self.key(0x31, 0x80), (0, 0x31))
        # Close: no more overlay draw or input.
        self.call('x70_menu_overlay_close')
        self.assertEqual(self.call('x70_menu_overlay_active'), 0)
        self.call('x70_menu_overlay_aux')
        self.assertEqual(self.var('probe_draws'), 1)
        keys = self.var('probe_keys')
        self.assertEqual(self.key(3)[0], 0)
        self.assertEqual(self.var('probe_keys'), keys)

    def test_release_after_close_is_still_swallowed(self):
        self.call('x70_menu_overlay_open', self.symbols['probe_overlay'])
        self.assertEqual(self.key(9)[0], 1)              # BACK closes the editor on press
        self.call('x70_menu_overlay_close')
        self.assertEqual(self.key(9, 0x80)[0], 1)        # its release never reaches stock
        self.assertEqual(self.key(9, 0x80)[0], 0)        # only once

    def test_menu_wins_while_active(self):
        self.call('x70_menu_overlay_open', self.symbols['probe_overlay'])
        self.h.write(ACTIVE, struct.pack('<I', 1))
        self.h.write(CURSOR, struct.pack('<I', 0xa9cc2c))
        self.call('x70_menu_overlay_aux')
        self.assertEqual(self.var('probe_draws'), 0)
        self.key(0x31)
        self.assertEqual(self.var('probe_keys'), 0)
        self.h.write(ACTIVE, struct.pack('<I', 0))
        self.call('x70_menu_overlay_aux')
        self.assertEqual(self.var('probe_draws'), 1)

    def test_extended_button_is_taken_and_notifications_pass(self):
        self.call('x70_menu_overlay_open', self.symbols['probe_overlay'])
        self.assertEqual(self.key(0x211), (1, 0x211))
        self.assertEqual((self.var('probe_last_key'),self.var('probe_keys')),(0x211,1))
        self.assertEqual(self.key(0x211,0x40)[0],1)
        self.call('x70_menu_overlay_close')
        self.assertEqual(self.key(0x211,0x80)[0],1)
        self.assertEqual(self.key(0x211,0x80)[0],0)
        self.call('x70_menu_overlay_open', self.symbols['probe_overlay'])
        for key in (0x300,0x816,0x829):self.assertEqual(self.key(key)[0],0)
        self.assertEqual(self.var('probe_keys'),1)

    def test_observer_sees_notifications_and_release_without_consuming(self):
        self.call('probe_anchor',3)
        self.assertEqual(self.key(0x816)[0],0)
        self.assertEqual(self.var('probe_observed'),0x816)
        self.assertEqual(self.key(7,0x80)[0],0)
        self.assertEqual(struct.unpack('<3I',self.h.read(self.symbols['probe_observed'],12)),(7,0,0x80))


if __name__ == '__main__':
    unittest.main(verbosity=2)
