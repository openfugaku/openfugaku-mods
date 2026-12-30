"""Real menu hooks in DriverHarness; packet-read and redraw are declared
task boundaries. Held-key routing also covers a newly opened overlay.
RustBoard/ADC stock teardown is exercised by rewrite_render.py.
"""
import json
import struct
import unittest
from elftools.elf.elffile import ELFFile

if __package__:
    from . import test_overlay as overlay
else:
    from decomp.mods.lib.menu.tests import test_overlay as overlay
LIB, ACTIVE, CURSOR, modtest = overlay.LIB, overlay.ACTIVE, overlay.CURSOR, overlay.modtest


class RewriteTests(overlay.OverlayTests):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB/'tests/rewrite-probe')
        cls.manifest = json.loads((cls.build/'manifest.json').read_text())
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    # These three inherited tests belong to the different overlay fixture.
    test_routes_draw_and_keys_outside_menus = None
    test_release_after_close_is_still_swallowed = None
    test_menu_wins_while_active = None

    def put(self, address, value):
        self.h.write(address, struct.pack('<I', value))

    def configure(self, result=-0x109, open_overlay=False):
        for name, value in [('probe_result', result & 0xffffffff), ('probe_open_overlay', int(open_overlay))]:
            self.h.replace_payload(self.symbols[name], struct.pack('<I', value),
                reason='Declared fixture callback return/overlay-open options')

    def parent(self):
        self.put(ACTIVE, 1)
        self.put(CURSOR, 0xa9cc2c)
        self.put(CURSOR+8, next(row for row in range(64)
            if self.call('x70_menu_row_item', 0xa9cc2c, row) == self.symbols['probe_item']))

    def custom(self):
        self.put(ACTIVE, 1)
        self.put(CURSOR, self.call('x70_menu_item_node', self.symbols['probe_item']))

    def test_activate_opens_overlay_held_key_stays_with_stock(self):
        self.parent()
        self.configure(open_overlay=True)
        redraws = []
        self.h.stub(self.symbols['x70_menu_redraw'], lambda c: redraws.append(1) or 0,
            label='declared redraw boundary: distinguish overlay-open from pass-to-stock')
        self.assertEqual(self.key(1), (0, 9))
        self.assertEqual(self.var('probe_activations'), 1)
        self.assertEqual(self.var('x70_menu_overlay_item'), self.symbols['probe_overlay'])
        self.assertEqual(len(redraws), 1)  # overlay-open only; no extra menu redraw
        self.put(ACTIVE, 0)  # stock BACK has closed the menu
        for phase in (0x40, 0x40, 0x80):
            self.assertEqual(self.key(1, phase), (0, 9))
        self.assertEqual(self.var('probe_keys'), 0)
        self.assertEqual(self.var('x70_menu_rewrite_keys'), 0)
        self.assertEqual(self.key(1), (1, 1))  # a fresh press reaches the overlay
        self.assertEqual(self.var('probe_keys'), 1)

    def test_custom_input_rewrites_repeats_and_release_after_close(self):
        self.custom()
        posts = len(self.posts)
        self.assertEqual(self.key(5), (0, 9))
        self.assertEqual(len(self.posts), posts)
        self.assertEqual(self.var('x70_menu_swallowed_keys'), 0)
        self.assertEqual(self.key(5, 0x40), (0, 9))
        self.put(ACTIVE, 0)
        self.assertEqual(self.key(5, 0x80), (0, 9))
        self.assertEqual(self.var('x70_menu_rewrite_keys'), 0)
        self.assertEqual(self.key(5, 0x80), (0, 5))
        self.assertEqual(self.var('probe_inputs'), 1)

    def test_default_and_consumed_returns_keep_mapping(self):
        self.custom()
        self.configure(-1)
        self.assertEqual(self.key(1), (1, 1))
        self.assertEqual(self.var('probe_events'), 1)
        self.assertEqual(self.key(1, 0x80), (1, 1))
        self.configure(0)
        self.assertEqual(self.key(1), (1, 1))
        self.assertEqual(self.var('probe_events'), 1)
        self.assertEqual(self.var('x70_menu_rewrite_keys'), 0)

    def test_parent_default_and_consumed_returns(self):
        self.parent()
        self.configure(-1)
        self.assertEqual(self.key(1), (0, 1))
        self.configure(7)
        self.assertEqual(self.key(1), (1, 1))
        self.put(ACTIVE, 0)
        self.assertEqual(self.key(1, 0x80), (1, 1))

    def test_out_of_range_keys_and_returns_never_rewrite(self):
        self.custom()
        self.assertEqual(self.key(1), (0, 9))
        for key in (0, 6, 7, 8, 10, 31, 32, 33, 63, 64, 65, 0xffffffff):
            for phase in (0, 0x40, 0x80):
                self.assertEqual(self.key(key, phase), (0, key))
                self.assertEqual(self.var('x70_menu_rewrite_keys'), 1 << 1)
        self.assertEqual(self.var('probe_inputs'), 1)
        self.assertEqual(self.key(1, 0x80), (0, 9))
        for result in (-0xff, -0x140):
            self.configure(result)
            self.assertEqual(self.key(1), (1, 1))
            self.assertEqual(self.key(1, 0x80), (1, 1))
        self.assertEqual(self.var('x70_menu_rewrite_keys'), 0)

    def test_rewrite_code_endpoints(self):
        self.parent()
        for code in (0, 63):
            self.configure(-0x100-code)
            self.assertEqual(self.key(1), (0, code))
            self.assertEqual(self.key(1, 0x80), (0, code))
        self.assertEqual(self.var('x70_menu_rewrite_keys'), 0)


if __name__ == '__main__':
    unittest.main(verbosity=2)
