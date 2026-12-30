"""DriverHarness routing and held-key bookkeeping. The stock UI event queue
is an explicit boundary; teardown_render.py runs the queued packets and
teardown through real RustBoard UI tasks and ADC inputs.
"""
import json
import struct
import unittest
from elftools.elf.elffile import ELFFile
if __package__:
    from . import test_overlay as overlay
else:
    from decomp.mods.lib.menu.tests import test_overlay as overlay
LIB, CURSOR, ACTIVE, modtest = overlay.LIB, overlay.CURSOR, overlay.ACTIVE, overlay.modtest

FLAGS = 0xcb05d8 + 0xc518
DEPTH = CURSOR + 0x1360


class TeardownTests(unittest.TestCase):
    call = overlay.OverlayTests.call
    var = overlay.OverlayTests.var
    key = overlay.OverlayTests.key

    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB/'tests/teardown-probe')
        cls.manifest = json.loads((cls.build/'manifest.json').read_text())
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def setUp(self):
        overlay.OverlayTests.setUp(self)
        self.sent = []
        self.queue_result = 0
        self.h.stub(0x8faf8c, lambda c: self.sent.append((c.arg(0), c.arg(1))) or self.queue_result,
            label='declared asynchronous UI key queue with fixture failure result; full processing in RustBoard')

    def put(self, address, value): self.h.write(address, struct.pack('<I', value))
    def get(self, address): return int.from_bytes(self.h.read(address, 4), 'little')
    def current(self, item=None, depth=2):
        node = 0xa9cc2c if item is None else self.call('x70_menu_item_node', self.symbols[item])
        self.put(CURSOR, node); self.put(ACTIVE, 1); self.put(DEPTH, depth)
        return node

    def test_release_after_stock_right_enters_custom_clears_direction_flag(self):
        self.current('probe_custom', 3)
        # Stock RIGHT opened the screen; its release now lands in the mod.
        self.put(FLAGS, (1 << 5) | (1 << 6))
        self.assertEqual(self.key(5, 0x40), (1, 5))
        self.assertEqual(self.get(FLAGS), (1 << 5) | (1 << 6))
        self.assertEqual(self.key(5, 0x80), (1, 5))
        self.assertEqual(self.get(FLAGS), 1 << 6)
        self.assertEqual(self.call(0x106a4b0, 0), 1)  # real stock BACK direction gate

    def test_release_after_custom_closed_still_clears_held_flag(self):
        self.current('probe_custom', 3)
        self.put(FLAGS, 1 << 2)
        self.assertEqual(self.key(2), (1, 2))
        self.put(ACTIVE, 0)
        self.assertEqual(self.key(2, 0x80), (1, 2))
        self.assertEqual(self.get(FLAGS), 0)

    def test_list_action_queues_stock_back_without_redraw(self):
        self.current()
        self.put(CURSOR+8, next(row for row in range(64)
            if self.call('x70_menu_row_item', 0xa9cc2c, row) == self.symbols['probe_list_close']))
        posts = len(self.posts)
        self.assertEqual(self.key(1), (1, 1))
        self.assertEqual(self.var('probe_close_result'), 0)
        self.assertEqual(self.sent, [(9, 0), (0x89, 0)])
        self.assertEqual(len(self.posts), posts)
        self.assertEqual(self.key(9), (0, 9))
        self.assertEqual(self.call('x70_menu_dispatch', 2, 1, 0x1f, 0), 0xffffffff)
        self.put(ACTIVE, 0)  # stock leave completion, declared queue boundary
        self.assertEqual(self.key(9, 0x80), (0, 9))
        self.assertEqual(self.var('x70_menu_close_pending'), 0)

    def test_card_and_popup_ascend_then_stock_back(self):
        for item, depth in (('probe_page', 3), ('probe_choice', 4)):
            with self.subTest(item=item):
                self.sent.clear()
                self.current(item, depth)
                self.assertEqual(self.call('x70_menu_close'), 0)
                while depth > 2:
                    self.assertEqual(self.key(9), (0, 4))
                    self.assertEqual(self.call('x70_menu_dispatch', 0x11, 1, 0x1f, 0), 0xffffffff)
                    depth -= 1
                    self.current('probe_page' if depth == 3 else None, depth)
                    self.assertEqual(self.key(9, 0x80), (0, 4))
                self.assertEqual(self.key(9), (0, 9))
                self.put(ACTIVE, 0)
                self.assertEqual(self.key(9, 0x80), (0, 9))
                self.assertEqual(self.var('x70_menu_close_pending'), 0)
                self.assertEqual(self.sent, [(9, 0), (0x89, 0)] * (3 if item == 'probe_choice' else 2))

    def test_parentless_picker_closes_without_changing_its_value(self):
        # An ordinary STD popup needs LEFT to ascend. A parentless native
        # Fn picker instead closes on BACK even at the same cursor depth.
        node=self.h.alloc(0x24,data=struct.pack('<9I',0,0,0,0,0,0,0,0,0))
        self.put(CURSOR,node);self.put(ACTIVE,1);self.put(DEPTH,4)
        self.assertEqual(self.call('x70_menu_close'),0)
        self.assertEqual(self.key(9),(0,9))
        self.put(ACTIVE,0)
        self.assertEqual(self.key(9,0x80),(0,9))
        self.assertEqual(self.var('x70_menu_close_pending'),0)
        self.assertEqual(self.sent,[(9,0),(0x89,0)])

    def test_internal_execution_events_pass_while_closing(self):
        self.current('probe_page', 3)
        self.call('x70_menu_close')
        self.assertEqual(self.key(0x83a), (0, 0x83a))
        self.assertEqual(self.var('x70_menu_close_pending'), 1)

    def test_trigger_release_cleans_swallowed_bits_while_closing(self):
        self.current(); self.put(CURSOR+8, next(row for row in range(64)
            if self.call('x70_menu_row_item', 0xa9cc2c, row) == self.symbols['probe_list_close']))
        self.key(1)
        self.assertEqual(self.var('x70_menu_swallowed_keys'), 1 << 1)
        self.assertEqual(self.key(1, 0x80), (1, 1))
        self.assertEqual(self.var('x70_menu_swallowed_keys'), 0)

    def test_no_progress_aborts_without_unbounded_back_requests(self):
        self.current('probe_page', 3)
        self.call('x70_menu_close')
        self.assertEqual(self.key(9), (0, 4))
        self.assertEqual(self.key(9, 0x80), (0, 4))
        self.assertEqual(self.key(9), (1, 9))  # stock never ascended
        self.assertEqual(self.var('x70_menu_close_pending'), 0)
        self.assertEqual(len(self.sent), 4)

    def test_inactive_and_duplicate_requests_are_idempotent(self):
        self.assertEqual(self.call('x70_menu_close'), 0)
        self.assertEqual(self.sent, [])
        self.current(); self.call('x70_menu_close'); self.call('x70_menu_close')
        self.assertEqual(len(self.sent), 2)

    def test_unsupported_state_and_queue_failure_return_error(self):
        self.current(); self.put(0xcbd3ec, 4)
        self.assertEqual(self.call('x70_menu_close'), 0xffffffff)
        self.assertEqual(self.sent, [])
        self.put(0xcbd3ec, 0)
        self.queue_result = 1
        self.assertEqual(self.call('x70_menu_close'), 0xffffffff)
        self.assertEqual(self.var('x70_menu_close_pending'), 0)


if __name__ == '__main__': unittest.main(verbosity=2)
