"""Execute checklist handoff return policy with explicit native UI boundaries."""
import ctypes
import json
from pathlib import Path
import struct
import unittest

import pytest

from elftools.elf.elffile import ELFFile

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.core_devices import kernel_timers
from tools.emulator.prepare.harness import FirmwareHarness
from tools.focalized_ui.model import MenuItem
from tools.focalized_ui.observation import X70_MENU_CHILD_END_KEY

WAITING, RESUME, CLOSED, FAILED, ROOT_READY = range(5)
SPECS = ('focalized-ui', 'aspect-ratio')


class HandoffReturnTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('focalized-ui')
        cls.manifest = json.loads((cls.build / 'manifest.json').read_text())
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in
                           ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        cls.stock = modtest.mod.build.read_symbols('app')

    def setUp(self):
        self.h = FirmwareHarness(firmware='x70-110',
            sections=('kernel0', 'section4', 'section5', 'overlay48'),
            ram_fixture=((self.symbols['menu_cursor'], bytes(0x136c)),),
            payloads=tuple((int(r['address'], 16), (self.build / r['file']).read_bytes())
                           for r in self.manifest['regions']))
        self.addCleanup(self.h.board.close)
        # The handoff logs through x70_timer_clock_read, which reads the kernel timer.
        self.h.attach(kernel_timers())
        self.scene, self.page, self.keyboard = 0x116, 0, 0
        self.posts = []
        self.h.stub(self.symbols['overlay_current_event_id'], lambda c: self.scene,
                    label='native scene queue fixture: root scene until queued card redraw')
        self.h.stub(self.symbols['overlay_current_event_reset_alias'], lambda c: self.page,
                    label='native scene page fixture')
        self.h.stub(self.symbols['ui_send_event'], lambda c: self.posts.append(c.arg(0)) or 0,
                    label='native activation key queue; dispatch occurs after begin returns')
        # complete_input advances these native queues explicitly after release.
        # No RTOS callback tables are initialized in this isolated harness.
        self.jobs = []
        self.h.stub(self.symbols['x70_screen_overlay_post'],
                    lambda c: self.jobs.append(c.arg(0)) or 0,
                    label='screen-overlay completion queue held until fixture advances')
        self.h.stub(self.symbols['x70_menu_post'],
                    lambda c: self.jobs.append(c.arg(0)) or 0,
                    label='menu completion queue held until fixture advances')
        self.h.stub(self.symbols['FM_TextEntry_active'], lambda c: self.keyboard,
                    label='native text editor owns the same card cursor until canceled')
        self.parent = self.h.alloc(0x24, data=bytes(0x24))
        self.child = self.h.alloc(0x24, data=bytes(0x24))
        rows = self.h.alloc(16, data=struct.pack('<IIII', 7, self.child, X70_MENU_CHILD_END_KEY, 0))
        self.put(self.parent + 0x18, rows)
        self.put(self.child + 4, 5)  # Native activation uses CONFIRM.
        self.put(self.symbols['menu_cursor'], self.parent)
        self.put(self.symbols['menu_cursor'] + 0x1368, 1)
        item = MenuItem(kind=3, stock_parent=self.parent, stock_node=self.child, key=7)
        self.set_handoff(item)
        # Production page declaration and resolver boundary; the declared node
        # belongs to this isolated cursor fixture instead of an initialized tree.
        self.opener = self.symbols['aspect_ratio_editor_item']
        self.h.stub(self.symbols['x70_menu_page_opener'], lambda c: self.opener,
                    label='current declared card opener fixture')
        self.h.stub(self.symbols['x70_menu_item_node'], lambda c: self.parent,
                    label='declared card node fixture')

    def put(self, address, value):
        self.h.write(address, struct.pack('<I', value))

    def variable(self, name, value):
        self.h.replace_payload(self.symbols[name], struct.pack('<I', value),
                               reason='Declared handoff state fixture: ' + name)

    def call(self, name, *arguments):
        result = self.h.call(self.symbols[name], arguments, max_instructions=200_000)
        self.assertTrue(result['returned'], result.get('failure'))
        return result['return_value']

    def capture_neutral(self):
        depth = self.word(self.symbols['menu_cursor'] + 0x1360)
        self.put(self.symbols['menu_cursor'] + 0x1360, 2)
        self.call('Focalized_sessionStockCaptureSelection', self.h.alloc(4, data=bytes(4)))
        self.put(self.symbols['menu_cursor'] + 0x1360, depth)

    def set_handoff(self, item):
        self.item_address = self.h.alloc(ctypes.sizeof(item), data=bytes(item))
        self.capture_neutral()
        self.call('Focalized_sessionStockHandoff', self.item_address)

    def complete_input(self):
        # The driver's awaited key: stock's menu queue takes it, then its
        # scene queue finishes the work it queued.
        self.drain_job()
        self.drain_job()

    def begin(self):
        self.assertEqual(self.call('Focalized_sessionStockBeginHandoff'), WAITING)
        self.assertEqual(len(self.posts), 2)
        self.complete_input()
        self.put(self.symbols['menu_cursor'], self.child)
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), WAITING)

    def test_playback_operation_cancel_returns_to_its_native_choice_table(self):
        self.opener = 0
        self.put(self.parent, 0x37)
        self.put(self.parent + 8, 0x342)
        address = self.item_address
        declaration = self.call('Focalized_RowDeclaration_x70_110', self.parent, self.child, 7)
        self.put(address + MenuItem.declaration.offset, declaration)
        # The driver activates the leaf once stock shows its choice table.
        self.scene = self.page = 0x17b
        self.call('Focalized_sessionStockBeginHandoff')
        self.complete_input()
        self.scene = self.page = 0x146
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), WAITING)
        self.scene = self.page = 0x17b
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), RESUME)

    def test_live_canvas_keeps_menu_key_ownership_over_idle_rec(self):
        # Film Editor's canvas runs over the ordinary idle REC controller.
        # MENU tunes a control there; it must not arm GL root entry.
        self.put(self.symbols['menu_cursor'] + 0x1368, 0)
        self.put(self.symbols['g_00cbd3e0'], 3)
        self.put(self.symbols['g_015e4ebc'] + 0x8c, 4)
        self.assertEqual(self.call('Focalized_sessionStockFocus'), 0)  # SHOOTING
        self.variable('x70_menu_overlay_item', self.parent)
        self.assertEqual(self.call('Focalized_sessionStockFocus'), 1)  # STOCK_SCREEN
        self.put(self.symbols['g_00cbd3e0'], 4)
        self.page = 0xf0  # PLAYSTART, the ordinary playback display.
        self.assertEqual(self.call('Focalized_sessionStockFocus'), 1)
        self.variable('x70_menu_overlay_item', 0)
        self.assertEqual(self.call('Focalized_sessionStockFocus'), 4)  # PLAYBACK

    def test_playback_operations_keep_menu_ok_on_the_stock_screen(self):
        # 8175b995e7 makes RESIZE, SLIDE SHOW and PRINT ORDER plain switches
        # to stock. Their OK belongs to the operation, not GL's menu opener.
        self.put(self.symbols['menu_cursor'] + 0x1368, 0)
        self.put(self.symbols['g_00cbd3e0'], 4)
        for self.page in (0x126, 0x127, 0x13a, 0x13b, 0x13c, 0x13d, 0x146):
            with self.subTest(page=hex(self.page)):
                self.assertEqual(self.call('Focalized_sessionStockFocus'), 1)
        # PLAYSTART, PLAYMODE and PLAYINFO, including their display variants.
        for self.page in range(0xf0, 0xfc):
            with self.subTest(page=hex(self.page)):
                self.assertEqual(self.call('Focalized_sessionStockFocus'), 4)

    def test_image_display_commit_updates_the_live_rec_view_mode(self):
        inputs = self.symbols['ui_input_settings']
        self.put(inputs, 1)
        self.put(inputs + 0xe8, 0x82)  # Review OFF before the commit.
        events = []
        self.h.stub(self.symbols['qfn_stock_menu_apply'],
                    lambda c: events.append(('apply', c.arg(1))) or 0,
                    label='stock choice has saved IMAGE DISP. before publishing live inputs')
        saved = [3]
        self.h.stub(self.symbols['qfn_stock_current'], lambda c: saved[0],
                    label='native stock action supplies its current choice')
        self.h.stub(self.symbols['ui_setting_availability'], 0,
                    label='declared IMAGE DISP. choices are available')
        self.h.stub(self.symbols['ui_setting_get_current_profile_value_forward'], lambda c: saved[0],
                    label='native profile contains the accepted IMAGE DISP. value')
        self.h.stub(self.stock['setting_value_is_available'],
                    lambda c: events.append(('available', c.arg(0), c.arg(1), c.arg(2))) or 1,
                    label='the selected review mode is available in this record mode')
        self.h.stub(self.symbols['ui_input_swap_state'],
                    lambda c: events.append(('snapshot', self.word(inputs + 0xe8))) or 0,
                    label='retain the updated recording input snapshot')
        self.h.stub(self.symbols['ui_apply_record_params_after_avout'],
                    lambda c: events.append(('publish', self.word(inputs + 0xe8))) or 0,
                    label='records a REC parameter request, which SET-UP must not start')
        self.call('FM_StockAction_boot')
        screen_setup = self.word(self.symbols['menu_tree_roots'] + 0x58 * 4)
        action = self.call('FM_StockMenu_rowId', screen_setup, 0)
        for key, value, mode in ((0, 3, 0x98), (3, 0, 0x97), (2, 1, 0x97), (5, 5, 0x82)):
            with self.subTest(key=key):
                saved[0] = value
                events.clear()
                self.assertEqual(self.call('FM_Action_apply', action, key), 0)
                self.assertEqual(events, [('apply', key), ('available', 1, 6, mode),
                                          ('snapshot', mode)])
                self.assertEqual(self.word(inputs + 0xe8), mode)
                self.assertEqual(self.word(inputs + 0xe8), mode)

    def word(self, address):
        return int.from_bytes(self.h.read(address, 4), 'little')

    def test_a_completed_open_retires_the_ancestor_replay_expectation(self):
        self.opener = 0
        self.variable('driver_key_expected', self.parent)
        self.assertEqual(self.call('Focalized_sessionStockBeginHandoff'), WAITING)
        self.assertEqual(self.word(self.symbols['driver_key_expected']), 0)
        self.complete_input()
        self.assertEqual(self.call('Focalized_sessionStockRestore'), RESUME)

    def test_declared_child_returns_despite_queued_scene_change(self):
        self.begin()
        self.scene, self.page = 0x188, 3
        self.put(self.symbols['menu_cursor'], self.child)
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), WAITING)
        self.put(self.symbols['menu_cursor'], self.parent)
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), RESUME)

    def test_same_cursor_text_editor_must_close_before_resuming(self):
        self.begin()
        self.put(self.symbols['menu_cursor'], self.parent)
        self.scene, self.page, self.keyboard = 0x188, 3, 1
        for _ in range(2):
            self.assertEqual(self.call('Focalized_sessionStockReconcile'), WAITING)
        self.keyboard = 0
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), RESUME)

    def test_stock_page_still_requires_its_original_scene(self):
        self.opener = 0
        self.begin()
        self.put(self.symbols['menu_cursor'], self.parent)
        self.scene = 0x188
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), WAITING)
        self.scene = 0x116
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), RESUME)

    def test_gl_wb_shift_redraws_do_not_post_native_handoff_work(self):
        # WB SHIFT now stays in OPEN with the list app. Resident stock
        # draws may still be observed, but they must not reconcile a native
        # subscreen or enqueue GL work on every frame.
        self.variable('Focalized_sessionPhase', 2)  # OPEN
        self.page = 0xe4
        callbacks, wakes = [], []
        self.h.stub(self.symbols['x70_compositor_hold_stock'], lambda context: 0,
                    label='observe compositor ownership policy without display hardware')
        self.h.stub(self.symbols['FM_Tasks_callOnStack'],
                    lambda context: callbacks.append(context.arg(1)) or 0,
                    label='record the native scene observer scheduling boundary')
        self.h.stub(self.symbols['FM_FocalHost_schedule'], lambda context: wakes.append(1) or 0,
                    label='observe key-completion wakeups independently of frame redraws')
        for _ in range(8):
            self.call('observe_scene')
        self.assertEqual(callbacks, [])
        self.assertEqual(wakes, [])
        self.call('stock_input_completed')
        self.assertEqual(wakes, [])  # OPEN has no switch to stock to follow.
        self.assertFalse(self.call('Focalized_sessionStockHandingOff'))

    def test_only_taken_input_is_published_after_handlers_return(self):
        status = self.symbols['FM_FocalHostStatus']
        before = self.word(status + 12)
        self.h.stub(self.symbols['FM_FocalHost_schedule'], lambda context: 0,
                    label='the host posts layout after dispatch')
        self.call('input_dispatched', 0)
        self.assertEqual(self.word(status + 12), before)
        self.call('input_dispatched', 1)
        self.assertGreater(self.word(status + 12), before)

    def nested_handoff(self):
        root = self.h.alloc(0x24, data=bytes(0x24))
        rows = self.h.alloc(16, data=struct.pack('<IIII', 31, self.parent, X70_MENU_CHILD_END_KEY, 0))
        self.put(root + 0x18, rows)
        self.put(self.parent + 0x14, root)
        self.put(self.symbols['menu_cursor'], root)
        self.put(self.symbols['menu_cursor'] + 0x1360, 2)
        self.capture_neutral()
        self.jobs = []
        self.h.stub(self.symbols['FM_FocalHost_schedule'], lambda c: 0,
                    label='session scheduling observed through explicit reconcile calls')
        self.h.stub(self.symbols['ui_dispatch_menu_cursor_and_save_event'],
                    lambda c: self.fail('Ancestor descent must use the native key queue'),
                    label='reject cursor-only descent in the nested handoff regression')
        self.opener = 0

    def drain_job(self):
        result = self.h.call(self.jobs.pop(0), (), max_instructions=200_000)
        self.assertTrue(result['returned'], result.get('failure'))

    def test_nested_handoff_waits_for_both_native_queues_before_activating_leaf(self):
        self.nested_handoff()
        self.assertEqual(self.call('Focalized_sessionStockBeginHandoff'), WAITING)
        self.assertEqual(len(self.posts), 2)  # Enter SCREEN SET-UP, not its popup.
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), WAITING)
        self.put(self.symbols['menu_cursor'], self.parent)
        self.scene, self.page = 0x188, 0x188
        self.drain_job()  # UI consumed RIGHT; UILIB still has its scene work.
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), WAITING)
        self.assertEqual(len(self.posts), 2)
        self.drain_job()
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), WAITING)
        self.assertEqual(len(self.posts), 4)  # Only now activate the leaf.
        self.complete_input()
        self.put(self.symbols['menu_cursor'], self.child)
        self.scene, self.page = 0x189, 0x189
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), WAITING)
        self.put(self.symbols['menu_cursor'], self.parent)
        self.scene, self.page = 0x188, 0x188
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), RESUME)

    def test_nested_handoff_refuses_a_key_that_did_not_enter_its_ancestor(self):
        self.nested_handoff()
        self.assertEqual(self.call('Focalized_sessionStockBeginHandoff'), WAITING)
        self.drain_job()
        self.drain_job()
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), FAILED)  # STOCK_FAILED
        self.assertEqual(len(self.posts), 2)

    def test_nested_return_waits_for_native_ascent_before_restoring_gl(self):
        self.nested_handoff()
        root = int.from_bytes(self.h.board.read_memory(self.symbols['menu_cursor'], 4, 0), 'little')
        self.assertEqual(self.call('Focalized_sessionStockBeginHandoff'), WAITING)
        self.put(self.symbols['menu_cursor'], self.parent)
        self.drain_job()
        self.drain_job()
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), WAITING)
        # Stock has taken the leaf's activation key and returned, as before
        # RETURNING: restore runs only after reconcile's RESUME.
        self.complete_input()
        self.assertEqual(self.call('Focalized_sessionStockRestore'), WAITING)
        self.assertEqual(len(self.posts), 6)
        self.assertEqual(self.call('Focalized_sessionStockRestore'), WAITING)
        self.put(self.symbols['menu_cursor'], root)
        self.drain_job()
        self.assertEqual(self.call('Focalized_sessionStockRestore'), WAITING)
        self.drain_job()
        self.assertEqual(self.call('Focalized_sessionStockRestore'), RESUME)

    def test_native_action_after_virtual_root_reload_synchronizes_then_keeps_its_target(self):
        setup, shooting = self.symbols['ui_setup_menu_node'], self.symbols['ui_shooting_menu_node']
        self.put(self.symbols['menu_cursor'], shooting)
        item = MenuItem(kind=3, stock_parent=setup, stock_node=self.child, key=7)
        self.set_handoff(item)
        self.assertTrue(self.call('Focalized_sessionStockReplaying'))
        self.assertFalse(self.posts)
        selected = []
        self.h.stub(self.symbols['Focalized_sessionRootStep'], lambda context: ROOT_READY,
                    label='native root controller has reached the requested SET-UP root')
        self.h.stub(self.symbols['Focalized_sessionStockBeginHandoff'],
                    lambda context: selected.append(1) or WAITING,
                    label='resume the pending operation after root synchronization')
        self.assertEqual(self.call('Focalized_sessionStockReconcile'), WAITING)
        self.assertEqual(selected, [1])
