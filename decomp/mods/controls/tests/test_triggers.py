"""ARM trigger lifetimes with declared timer, queue and action sinks."""
import os
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[4]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.walkthroughs.inventory import Inventory


class TriggerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.shared('x70-release')
        cls.inventory = Inventory(cls.build)

    def setUp(self):
        self.fixture = NativeFixture(self.build, extra_sections=('overlay4a', 'overlay4b'),
                                     max_instructions=100_000_000, stages=('overlays',),
                                     menu_posts='drain')
        self.s = {**self.inventory.camera_catalog.stock_symbols(), **self.inventory.symbols}
        self.phases, self.timers, self.posts = [], [], []
        self.timer_result = 0
        self.fixture.put(self.s['frame_policy'] + 0xce08, 3)
        self.fixture.put(self.s['menu_cursor'] + self.inventory.menu['cursor_active'], 0)
        self.fixture.h.stub(self.s['snap_trigger_phase'],
            lambda ctx: self.phases.append((ctx.arg(0), ctx.arg(1))) or 0,
            label='Isolated trigger effect sink; native binding/adapter/lifetime code executes')
        def timer(ctx):
            if not self.timer_result:
                self.timers.append((ctx.arg(2), ctx.arg(3)))
            return self.timer_result
        self.fixture.h.unstub(self.s['x70_timer_start'])
        self.fixture.h.stub(self.s['x70_timer_start'], timer,
            label='Explicit timer scheduler sink; callbacks delivered separately in order')
        self.fixture.h.stub(self.s['ui_send_event'],
            lambda ctx: self.posts.append((ctx.arg(0), ctx.arg(1))) or 0,
            label='Explicit UI queue sink; packets delivered through the native filter')
        # Finish posts reserved before the background helper installed its
        # boot queue, then restore the real bounded post implementation.
        self.call('x70_menu_internal_resend_posts')
        while self.posts:
            self.call('x70_menu_internal_posted', *self.posts.pop(0))
        self.fixture.h.unstub(self.s['x70_menu_post'])
        self.filter = self.s['FM_Input_keyFilterDispatch']
        self.name = self.fixture.h.alloc(16)
        self.fixture.h.write(self.name, b'snap_focus\0')
        binding = self.call('fujimod_binding_from_name', self.name)
        self.assertNotEqual(binding, 0)
        # Catalog ordinal is resolved from the compiled schema vocabulary.
        self.aeaf = 7
        self.call('fujimod_binding_set', self.aeaf, binding)

    def call(self, name, *args):
        return self.fixture.call(self.s[name], args)

    def record(self, binding):
        """The enrollment behind the action assigned to a binding."""
        action = self.call('bindings_action', binding)
        self.assertNotEqual(action, 0xffffffff)
        enrollment = self.call('x70_qfn_binding_for_action', action)
        self.assertNotEqual(enrollment, 0)
        return enrollment

    def key(self, key=529, phase=0, operation=0):
        return self.fixture.call(self.filter, (key, operation, phase))

    def test_a_choice_action_can_own_tap_hold_and_release(self):
        self.fixture.h.write(self.name,b'software_nd\0')
        binding=self.call('fujimod_binding_from_name',self.name)
        self.assertNotEqual(binding,0)
        # FM_MenuShootingBound enrolls the real declaration during menu setup.
        self.assertEqual(self.fixture.get(self.s['software_nd_menu_status']), 0)
        action=self.record(binding)
        capacity = self.inventory.items[self.s['software_nd_item']]['choice_capacity']
        self.assertEqual(self.call('action_count', action), capacity)
        opened,chosen=[],[]
        self.fixture.h.stub(self.s['FM_DriveOffer_openPicker'],lambda ctx:opened.append(True) or 0,
            label='Explicit picker sink; the action hold and button lifetime execute')
        self.fixture.h.stub(self.s['software_nd_control_choose'],lambda ctx:chosen.append(ctx.arg(0)) or 0,
            label='Explicit strength sink; the action hold and button lifetime execute')
        self.assertEqual(self.call('bindings_button_start',self.aeaf,529,action),1)
        self.fixture.call(self.timers[0][1])
        key,operation=self.posts.pop()
        self.key(key,operation=operation)
        self.key(phase=0x80)
        self.assertEqual((opened,chosen),([True],[]))
        self.assertEqual(self.call('bindings_button_start',self.aeaf,529,action),1)
        self.key(phase=0x80)
        self.assertEqual(len(opened),1)
        self.assertEqual(len(chosen),1)

    def test_repeats_and_release_keep_the_original_owner_after_reassignment(self):
        self.assertEqual(self.key(), 1)
        self.assertEqual(self.key(phase=0x40), 1)
        self.call('fujimod_binding_set', self.aeaf, 0)
        self.assertEqual(self.key(phase=0x80), 1)
        self.assertEqual(self.phases, [(0, 529), (1, 529)])
        self.assertEqual(self.key(), 0)

    def test_hold_runs_once_on_ui_dispatch_then_releases(self):
        self.key()
        self.assertEqual(self.timers[0][0], 400)
        self.fixture.call(self.timers[0][1])
        self.assertEqual(self.phases, [(0, 529)])
        key, operation = self.posts.pop()
        self.key(key, operation=operation)
        self.key(key, operation=operation)
        self.key(phase=0x80)
        self.assertEqual(self.phases, [(0, 529), (2, 529), (1, 529)])

    def test_release_decides_a_due_hold_before_its_queued_notification(self):
        self.key()
        self.fixture.call(self.timers[0][1])
        self.key(phase=0x80)
        key, operation = self.posts.pop()
        self.key(key, operation=operation)
        self.assertEqual(self.phases, [(0, 529), (2, 529), (1, 529)])

    def test_an_old_timer_cannot_hold_a_new_press(self):
        self.key()
        self.key(phase=0x80)
        self.key()
        self.fixture.call(self.timers[0][1])
        self.assertEqual(self.posts, [])
        self.fixture.call(self.timers[1][1])
        self.key(phase=0x80)
        self.assertEqual(self.phases, [(0, 529), (1, 529), (0, 529), (2, 529), (1, 529)])

    def test_menu_entry_cancels_instead_of_snapping_on_release(self):
        self.key()
        self.fixture.put(self.s['menu_cursor'] + self.inventory.menu['cursor_active'], 1)
        self.fixture.call(self.timers[0][1])
        key, operation = self.posts.pop()
        self.key(key, operation=operation)
        self.fixture.put(self.s['menu_cursor'] + self.inventory.menu['cursor_active'], 0)
        self.key(phase=0x80)
        self.assertEqual(self.phases, [(0, 529), (3, 529)])

    def test_menu_input_cancels_without_waiting_for_hold_or_release(self):
        self.key()
        self.fixture.put(self.s['menu_cursor'] + self.inventory.menu['cursor_active'], 1)
        self.assertEqual(self.key(0xffff), 0)
        self.assertEqual(self.phases, [(0, 529), (3, 529)])
        self.fixture.put(self.s['menu_cursor'] + self.inventory.menu['cursor_active'], 0)
        self.key(phase=0x80)
        self.assertEqual(self.phases, [(0, 529), (3, 529)])

    def test_unavailable_trigger_owns_release_without_callbacks_or_timer(self):
        action = self.record(self.call('fujimod_binding_from_name', self.name))
        setting = self.fixture.get(action + self.inventory.qfn['setting'])
        status = [2]
        self.fixture.h.stub(self.fixture.get(setting + 32), lambda ctx: status[0],
            label='Explicit enrolled setting row availability')
        applied = self.fixture.get(self.s['fujimod_binding_actions_applied'])
        self.assertEqual(self.key(), 1)
        self.assertEqual(self.key(phase=0x40), 1)
        status[0] = 0  # Availability returning cannot revive an owned press.
        self.assertEqual(self.key(phase=0x80), 1)
        self.assertEqual(self.phases, [])
        self.assertEqual(self.timers, [])
        self.assertEqual(self.fixture.get(self.s['fujimod_binding_actions_applied']), applied)
        self.assertEqual(self.key(), 1)
        self.assertEqual(self.key(phase=0x80), 1)
        self.assertEqual(self.phases, [(0, 529), (1, 529)])
        self.assertEqual(self.timers[0][0], 400)

    def test_timer_failure_owns_the_paired_release_without_starting_an_action(self):
        self.timer_result = 1
        self.assertEqual(self.key(), 1)
        self.assertEqual(self.key(phase=0x40), 1)
        self.assertEqual(self.key(phase=0x80), 1)
        self.assertEqual(self.phases, [])

    def test_native_fn_assignment_uses_the_same_lifetime(self):
        self.assertEqual(self.call('x70_qfn_assign', 5, self.inventory.qfn_named_owner('snap_focus')), 0)
        self.assertEqual(self.call('x70_qfn_native_button', 39), 5)
        self.key(39)
        self.key(39, phase=0x80)
        self.assertEqual(self.phases, [(0, 39), (1, 39)])

    def test_posted_ui_callback_is_bounded_and_old_tokens_do_not_replay(self):
        calls = []
        self.fixture.h.stub(self.s['snap_recompose'], lambda ctx: calls.append(True) or 0,
            label='Isolated posted UI callback sink')
        for _ in range(16):
            self.assertEqual(self.call('x70_menu_post', self.s['snap_recompose']), 0)
        self.assertEqual(self.call('x70_menu_post', self.s['snap_recompose']), (-16) & 0xffffffff)
        old = self.posts[0]
        self.assertEqual(self.call('x70_menu_internal_posted', *old), 1)
        self.assertEqual(self.call('x70_menu_post', self.s['snap_recompose']), 0)
        self.assertEqual(self.call('x70_menu_internal_posted', *old), 1)
        self.assertEqual(calls, [True])
        self.assertEqual(self.call('x70_menu_internal_posted', *self.posts[-1]), 1)
        self.assertEqual(calls, [True, True])


if __name__ == '__main__':
    unittest.main()
