"""Generated guides select the full catalog once and verify native saves.

These authoring tests do not produce walkthrough evidence. Release coverage
still requires successful recordings through RustBoard.
"""
from contextlib import nullcontext
import json
from types import SimpleNamespace
import unittest

from tools.walkthroughs.__main__ import walkthroughs


class ValueGuideTests(unittest.TestCase):
    def guides(self):
        return list(walkthroughs(['lib-bindings'], target='x70-110'))

    def camera(self, function, count):
        from decomp.mods.lib.bindings.gen_catalog import stock_actions
        action = max(stock_actions('x70-110'), key=lambda action: len(action['values']))
        values = action['values']
        document = json.loads(function.walkthrough_card_files['FUJIMOD/SETTINGS.JSN'])
        binding = document['controls']['dial']['exposure_compensation_dial']
        state = SimpleNamespace(index=next(i for i, value in enumerate(values)
                                         if value['name'] == binding['positions'][0]), committed=[], opened=[], steps=[],
                                shooting=True, pending=None)
        camera = SimpleNamespace(symbols={'bindings_position_0': 100},
            inventory=SimpleNamespace(items={100: {'choice_count': count}}))

        def menu():
            return {'selected_item': {'value': state.index}, 'raw_items': list(range(count))}

        def until(direction, predicate, limit):
            # The first choice changes the fixture; later choices progress
            # monotonically through this segment's saved state.
            step = -1 if direction == 'up' else 1
            for _ in range(limit + 1):
                if predicate(menu()):
                    return
                state.index += step
                self.assertIn(state.index, range(count))
            self.fail('Generated choice is unreachable through native navigation')

        def press(key):
            self.assertEqual(key, 'menu')
            value = values[state.index]['name']
            self.assertNotEqual(value, binding['positions'][0], 'Unchanged defaults earn no native commit')
            state.pending = value
            state.committed.append(state.index)

        def verify_option(row, index, verify):
            self.assertEqual(row, 'bindings_position_0')
            self.assertEqual(state.committed[-1], index)
            self.assertEqual(state.pending, values[index]['name'])
            verify(camera, guide)
            self.assertEqual(binding['positions'][0], values[index]['name'])

        def step(title):
            state.steps.append(title)
            return nullcontext()

        def open_menu_item(item):
            if state.shooting:
                self.assertEqual(item, 'bindings_row_exposure_compensation_dial', 'Reopen the correct control alias after saving')
            state.shooting = False
            state.opened.append(item)

        def return_to_shooting():
            state.shooting = True
            if state.pending is not None:
                binding['positions'][0] = state.pending
                state.pending = None

        def wait_until(predicate, description, **kwargs):
            self.assertTrue(state.shooting, 'Settings writes require idle REC, not SET-UP')
            self.assertTrue(predicate(), description)

        camera.open_menu_item = open_menu_item
        camera.menu = menu
        camera.until = until
        camera.press = press
        camera.verify_option = verify_option
        camera.card_file = lambda path: json.dumps(document).encode('ascii')
        camera.wait_until = wait_until
        camera.return_to_shooting = return_to_shooting
        guide = SimpleNamespace(step=step)
        return camera, guide, state

    def test_batches_cover_every_compiled_value_once_with_a_real_change_and_save_check(self):
        from decomp.mods.lib.bindings.gen_catalog import stock_actions
        count = max(len(action['values']) for action in stock_actions('x70-110'))
        guides = self.guides()
        committed = []
        for _, item in guides:
            camera, guide, state = self.camera(item.function, count)
            item.function(camera, guide)
            self.assertLessEqual(len(state.committed), 32)
            self.assertEqual(len(state.steps), 2 * len(state.committed))
            self.assertEqual(state.opened, ['bindings_row_exposure_compensation_dial', 'bindings_position_0'] * len(state.committed))
            committed.extend(state.committed)
        self.assertEqual(committed, list(range(count)))

    def test_every_segment_has_an_independent_preboot_state_and_can_run_in_parallel(self):
        from tools.walkthroughs.__main__ import execution_plan, forest, partition
        guides = self.guides()
        plan, chains = execution_plan(guides)
        roots, children, preboot = forest(plan, chains)
        self.assertEqual(roots, [name for name, _ in guides])
        self.assertEqual(children, {})
        self.assertEqual(len({preboot(name) for name in roots}), len(guides))
        count = len(guides)
        expected = sorted(size for size in (count // 2, (count + 1) // 2) if size)
        self.assertEqual(sorted(map(len, partition(plan, chains, 2))), expected)

    def test_a_larger_linked_capacity_remains_a_failure(self):
        from decomp.mods.lib.bindings.gen_catalog import stock_actions
        count = max(len(action['values']) for action in stock_actions('x70-110'))
        _, item = self.guides()[0]
        camera, guide, _ = self.camera(item.function, count + 1)
        with self.assertRaisesRegex(AssertionError, 'compiled value capacity'):
            item.function(camera, guide)


if __name__ == '__main__':
    unittest.main()
