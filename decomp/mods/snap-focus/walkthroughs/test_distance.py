"""Guide authoring regressions; no native coverage is claimed by these tests."""
from contextlib import contextmanager
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from fujimod.walkthroughs import discover
from tools.walkthroughs.__main__ import execution_plan


DIRECTORY = Path(__file__).resolve().parent


class Guide:
    @contextmanager
    def step(self, *args, **kwargs):
        yield


class DistanceGuideTests(unittest.TestCase):
    def guides(self):
        return [guide for guide in discover(DIRECTORY) if guide.source.stem == 'distance']

    def test_all_ten_compiled_choices_have_distinct_executable_segments(self):
        guides = self.guides()
        self.assertEqual(len(guides), 10)
        self.assertEqual(len({guide.name for guide in guides}), 10)
        execution_plan([(f'snap-focus/{g.source.stem}/{g.name}', g) for g in guides])

    def test_q_has_a_recorded_branch_for_every_distance_and_trigger_workflow(self):
        guides = discover(DIRECTORY)
        q = [guide for guide in guides if guide.name.startswith('q_distance_')]
        self.assertEqual({guide.name for guide in q}, {f'q_distance_{i}' for i in range(10)})
        assignment = next(guide for guide in guides if guide.name == 'q_assignment')
        self.assertTrue(all(guide.start_from is assignment.function for guide in q))
        self.assertTrue({'stock_focus_lock', 'save_distance', 'unlocked_button',
                         'refocus_after_lock', 'native_function_button',
                         'distance_function_button', 'distance_binding'}
                        <= {guide.name for guide in guides})

    def test_held_instant_af_requires_a_new_completed_operation_on_each_hold(self):
        function = next(guide for guide in discover(DIRECTORY)
                        if guide.name == 'refocus_after_lock').function
        states = {70: 6, 131: 0}
        lens = {'motion': 0}
        camera = SimpleNamespace(symbols={'ui_current_operation_status': 0},
                                 catalog=SimpleNamespace(firmware_id='x70-110'))
        with patch.dict(function.__globals__, {
            '_signed': lambda camera, address, size: states[address // 2],
            '_lens': lambda camera: lens,
        }):
            for _ in range(2):
                complete = function.__globals__['_instant_af_finished'](camera)
                self.assertFalse(complete(None), 'Idle AF is not a new completed scan')
                states[131] = 1
                self.assertFalse(complete(None), 'A running AF operation is unfinished')
                states[131] = 0
                lens['motion'] = 1
                self.assertFalse(complete(None), 'Final lens movement must finish')
                lens['motion'] = 0
                states[70] = 7
                self.assertFalse(complete(None), 'C_REC 7 is not held ONEPUSH_AF completion')
                states[70] = 6
                self.assertTrue(complete(None), 'Completed held AF stays in C_REC 6')

    def test_each_choice_commits_after_native_seed_and_tests_downstream_result(self):
        for index, guide in enumerate(self.guides()):
            with self.subTest(choice=index):
                events = []
                camera = SimpleNamespace(symbols={'ui_input_settings': 0, 'snap_target': 1},
                    catalog=SimpleNamespace(entry={'id': 'x70-110'}, firmware_id='x70-110'),
                    word=lambda address: 0, set_display_level=lambda level: None,
                    set_focus_mode=lambda mode: events.append(('focus-switch', mode)))
                camera.verify_option = lambda item, value, verify: (
                    events.append(('verify', value)), verify(camera, Guide()))
                function = guide.function
                def select(camera, guide, choice):
                    events.append(('native-picker-commit', choice))
                def verify(camera, guide, choice, target):
                    events.append(('result', choice, target))
                with patch.dict(function.__globals__, {
                    '_select': select, '_verify': verify, '_signed': lambda *args: -26,
                    '_confirm_choice': lambda *args: None}):
                    function(camera, Guide())
                self.assertEqual(events[:3], [('focus-switch', 'mf'),
                    ('native-picker-commit', 2 if index == 0 else 0),
                    ('native-picker-commit', index)])
                self.assertEqual(events[3][0:2], ('verify', index))
                self.assertEqual(events[4][0:2], ('result', index))
                expected = (-26, 206, -26, -57, -73, -82, -93, -101, -119, -26)[index]
                self.assertEqual(events[4][2], expected)

    def test_saved_file_must_represent_target_and_enabled_state(self):
        function = self.guides()[0].function.__globals__['_saved']
        import json
        for enabled, metres, expected in ((True, 1.00109, True), (False, 1.00109, False),
                                         (True, 2.0, False)):
            with self.subTest(enabled=enabled, metres=metres):
                camera = SimpleNamespace(word=lambda name: 0, card_file=lambda path: json.dumps({
                    'snap_focus': {'enabled': enabled, 'distance_m': metres}}).encode())
                self.assertEqual(function(camera, 2, -26), expected)

    def test_saved_file_uses_schema_defaults_for_omitted_fields(self):
        function = self.guides()[0].function.__globals__['_saved']
        import json
        cases = (
            ({'distance_m': 1.49238}, 3, -57, True),
            ({'distance_m': 1.49238}, 0, -57, False),
            ({}, 2, -26, True),
            ({}, 3, -57, False),
            ({'enabled': False}, 0, -26, True),
            ({'enabled': False}, 2, -26, False),
            ({'distance_m': 0}, 8, -119, True),
            ({'hyperfocal': True}, 9, -26, True),
            ({}, 9, -26, False),
            ({'hyperfocal': True}, 2, -26, False),
        )
        for settings, index, target, expected in cases:
            with self.subTest(settings=settings, choice=index):
                camera = SimpleNamespace(word=lambda name: int(index == 9), card_file=lambda path: json.dumps({
                    'snap_focus': settings}).encode())
                self.assertEqual(function(camera, index, target), expected)

    def test_hyperfocal_label_matches_the_firmware_format(self):
        text = self.guides()[0].function.__globals__['_hyperfocal_text']
        self.assertEqual([text(target) for target in (-77, -34, -105, -118)],
                         ['H 2.2m', 'H 1.1m', 'H 6.5m', 'H 91m'])

    def test_saved_file_waits_for_missing_file_or_snap_section(self):
        function = self.guides()[0].function.__globals__['_saved']
        for data in (None, b'{"dev_tools":{"build_overlay":false}}'):
            with self.subTest(data=data):
                def card_file(path):
                    if data is None:
                        raise FileNotFoundError(path)
                    return data
                camera = SimpleNamespace(card_file=card_file)
                self.assertFalse(function(camera, 2, -26))

    def test_hero_demonstrates_visible_sharpening(self):
        guides = discover(DIRECTORY)
        ready = next(guide for guide in guides if guide.name == 'snap_hero_ready')
        hero = next(guide for guide in guides if guide.name == 'snap_focus')
        self.assertIs(hero.start_from, ready.function)
        steps, buttons, choices, checks = [], [], [], []
        class PreviewGuide:
            report = {}
            @contextmanager
            def step(self, title, **options):
                steps.append((title, options))
                yield
        imaging = dict(capture_color=dict(radiometry=dict(projection=dict(subject_distance_mm=2000))),
                       focus_axis=dict(infinity_position=-111, steps_per_mm=267))
        camera = SimpleNamespace(session=SimpleNamespace(state=None,
            sample=lambda pixels: {'ui': {'mode': 3}}), check=lambda state: state,
            board=SimpleNamespace(virtual_ticks=0, imaging_hardware=imaging),
            tap_control=buttons.append, word=lambda name: 0, symbols={'snap_target': 10},
            wait_until=lambda predicate, description: self.assertTrue(predicate(), description))
        camera.verify_option = lambda item, value, verify: (
            checks.append(('option', value)), verify(camera, PreviewGuide()))
        details = iter((.5, 2, 2))
        with patch.dict(hero.function.__globals__, {'_lens': lambda camera: dict(
                position=-73 if buttons else 227, direction=1 if buttons else 0, motion=0),
                '_reached': lambda camera, index: index == (4 if buttons else 1),
                '_detail': lambda camera: next(details), '_badge': lambda *args, **kwargs: None,
                '_runtime': lambda *args: 0, '_signed': lambda *args: -73,
                '_select': lambda camera, guide, index: choices.append(index),
                '_confirm_choice': lambda camera, guide, index: checks.append(('readback', index)),
                '_verify': lambda camera, guide, index, target: checks.append(('result', index))}):
            hero.function(camera, PreviewGuide())
        self.assertEqual(buttons, ['af_ae_lock_button'])
        self.assertEqual([title for title, _ in steps],
                         ['Subject at 2m, focus near 0.3m', 'Press AE/AF-L', 'Focused at 2m'])
        self.assertLessEqual(sum(options['hold'] for _, options in steps), 4.1)
        self.assertGreater(PreviewGuide.report['snap_scene_focus']['focused_detail'],
                           PreviewGuide.report['snap_scene_focus']['defocused_detail'])


if __name__ == '__main__':
    unittest.main()
