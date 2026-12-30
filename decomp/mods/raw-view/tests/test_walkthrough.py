"""Resolve the guide's stock DOF choice through the actual Fn6 menu edge."""
from contextlib import nullcontext
from types import SimpleNamespace
from unittest.mock import Mock, patch
import unittest

import numpy as np
from fujimod.walkthroughs.text import MenuReference
from emulator.viewer.camera_catalog import CameraCatalog
from emulator.viewer.catalog_resources import stock
from emulator.viewer.stock_menu import StockMenus
from tools.walkthroughs.__main__ import walkthroughs


class WalkthroughReferenceTests(unittest.TestCase):
    def test_fn_assignment_key_resolves_the_declared_action_owner(self):
        guide = dict(walkthroughs(['raw-view'], target='x70-110'))['raw-view/function/toggle']
        assignment_key = guide.function.__globals__['_assignment_key']
        layout = dict(used=0x100, bindings=0x104, capacity=1, owner=16, assignments=24)
        memory = {0x100: 1, 0x104: 0x2000, 0x200c: 0x3000,
                  0x2010: 0x4000, 0x2018: 2}
        camera = SimpleNamespace(inventory=SimpleNamespace(qfn=layout,
                symbols={'action_raw_view': 0x4000}),
            symbols={'x70_qfn_native_assignment_node': 99},
            word=lambda address: memory[address],
            menu=lambda: dict(pointer=99, raw_items=[dict(value=4), dict(value=47)]))
        self.assertEqual(assignment_key(camera, 'raw_view'), 47)

    def test_stock_dof_step_resolves_a_real_row_with_its_fn_selector_context(self):
        guide = dict(walkthroughs(['raw-view'], target='x70-110'))['raw-view/function/toggle']
        catalog = CameraCatalog.load('x70-110')
        image, symbols, _ = stock(catalog)
        graph = StockMenus(image, symbols, catalog)
        references = []
        def step(title):
            references.extend(part.value for part in title.interpolations
                              if isinstance(part.value, MenuReference))
            return nullcontext()
        menu = dict(pointer=1000, cursor=0, selected_item=dict(value=4),
            raw_items=[dict(index=0, value=4), dict(index=1, value=67)], item_statuses=[0, 0])
        camera = SimpleNamespace(return_to_shooting=Mock(), select_menu_item=Mock(), open_menu_item=Mock(),
            menu=lambda: menu, press=Mock(),
            symbols=dict(assigned=100), word=lambda address: 0,
            until=lambda key, predicate, limit: self.assertTrue(predicate(menu)))
        with patch.dict(guide.function.__globals__, _assignment_key=Mock(return_value=67)):
            guide.function.__globals__['_assign'](camera, SimpleNamespace(step=step), False)
        choice = references[-1]
        self.assertIsNotNone(choice.via)
        pointer = graph.pointer(choice.menu, choice.via)
        self.assertEqual(pointer, graph.row(graph.pointer(choice.via.menu), choice.via.key)['child'])
        row = graph.row(pointer, choice.key)
        # The checked stock Fn table at 0xa95d4c stores DOF's icon/name here.
        self.assertEqual(row['record'][:2], (2632, 2573))


class ScenePublicationTests(unittest.TestCase):
    def test_badge_waits_for_osd_in_both_toggle_directions(self):
        guide = dict(walkthroughs(['raw-view'], target='x70-110'))['raw-view/function/toggle']
        helper = guide.function.__globals__['_badge_after_toggle']
        off, on = np.zeros((8, 8), dtype=bool), np.ones((8, 8), dtype=bool)
        for enabled, stale, expected in ((1, off, on), (0, on, off)):
            with self.subTest(enabled=enabled):
                def wait(ready, description):
                    self.assertEqual([ready(), ready(), ready()], [False, False, True])
                camera = SimpleNamespace(wait_until=wait)
                with patch.dict(helper.__globals__,
                        capture_display=lambda *args, **kwargs: SimpleNamespace(png=lambda: b'frame'),
                        _badge_mask=Mock(side_effect=[stale, stale, expected]),
                        _badge=Mock(return_value=expected)):
                    self.assertEqual(helper(camera, off, enabled), 64 if enabled else 0)

    def test_waits_for_changed_and_restored_scanout_after_register_toggle(self):
        guide = dict(walkthroughs(['raw-view'], target='x70-110'))['raw-view/function/toggle']
        helper = guide.function.__globals__['_scene_after_toggle']
        stock = np.array([0., 80., 160.])
        raw = stock + 30
        for enabled, stale, expected in ((1, stock, raw), (0, raw, stock)):
            with self.subTest(enabled=enabled):
                observations = Mock(side_effect=[stale, stale, expected])
                polls = []
                def wait_until(predicate, description):
                    for _ in range(3):
                        polls.append(predicate())
                        if polls[-1]:
                            return
                    self.fail(description)
                camera = SimpleNamespace(wait_until=wait_until)
                with patch.dict(helper.__globals__, current_recording_thumbnail=observations):
                    np.testing.assert_array_equal(helper(camera, stock, enabled), expected)
                self.assertEqual(polls, [False, False, True])

    def test_blank_frame_cannot_satisfy_scene_restoration(self):
        guide = dict(walkthroughs(['raw-view'], target='x70-110'))['raw-view/function/toggle']
        helper = guide.function.__globals__['_scene_after_toggle']
        def wait_until(predicate, description):
            self.assertFalse(predicate())
            raise TimeoutError(description)
        camera = SimpleNamespace(wait_until=wait_until)
        with patch.dict(helper.__globals__, current_recording_thumbnail=Mock(return_value=np.zeros(3))):
            with self.assertRaisesRegex(TimeoutError, 'scanout'):
                helper(camera, np.zeros(3), 0)


class ParameterPublicationTests(unittest.TestCase):
    def test_waits_for_complete_upload_in_both_toggle_directions(self):
        guide = dict(walkthroughs(['raw-view'], target='x70-110'))['raw-view/function/toggle']
        helper = guide.function.__globals__['_parameters_after_toggle']
        raw_words = helper.__globals__['gen'].words()
        stock = dict.fromkeys(raw_words, 0) | {0x838: 0x100}
        raw = stock | raw_words
        for enabled, stale, expected in ((1, stock, raw), (0, raw, stock)):
            with self.subTest(enabled=enabled):
                partial = stale | {0x200: expected[0x200]}
                observations = Mock(side_effect=[stale, partial, expected])
                polls = []
                def wait_until(predicate, description):
                    for _ in range(3):
                        polls.append(predicate())
                        if polls[-1]:
                            return
                    self.fail(description)
                camera = SimpleNamespace(wait_until=wait_until)
                shadow = Mock(return_value=stock)
                with patch.dict(helper.__globals__, _registers=observations, film_words=shadow):
                    self.assertEqual(helper(camera, enabled), (stock, expected))
                self.assertEqual([args.args for args in shadow.call_args_list], [(camera,)] * 3)
                self.assertEqual(polls, [False, False, True])

    def test_restoration_uses_the_current_shadow_and_rejects_wrong_unmodified_words(self):
        guide = dict(walkthroughs(['raw-view'], target='x70-110'))['raw-view/function/toggle']
        helper = guide.function.__globals__['_parameters_after_toggle']
        old = {0x200: 0x1000100, 0x838: 1}
        current = old | {0x200: 0x12e023d, 0x838: 2}
        polls = []
        def wait_until(predicate, description):
            polls.append(predicate())
            self.assertFalse(polls[-1])
            polls.append(predicate())
            self.assertTrue(polls[-1], description)
        camera = SimpleNamespace(wait_until=wait_until)
        with patch.dict(helper.__globals__, _registers=Mock(return_value=current),
                        film_words=Mock(side_effect=[old, current])):
            self.assertEqual(helper(camera, 0), (current, current))
        self.assertEqual(polls, [False, True])


if __name__ == '__main__':
    unittest.main()
