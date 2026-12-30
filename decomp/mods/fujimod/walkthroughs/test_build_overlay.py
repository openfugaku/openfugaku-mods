"""Authoring regressions; these tests produce no UI screenshots or coverage."""
from contextlib import contextmanager
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from fujimod.walkthroughs import discover
from tools.walkthroughs.target import selected


DIRECTORY = Path(__file__).resolve().parent


class BuildIdentityGuideTests(unittest.TestCase):
    def function(self):
        with selected('x70-110', ('fujimod', 'focalized-ui')):
            guides = [guide for guide in discover(DIRECTORY) if guide.source.stem == "build_overlay"]
        self.assertEqual(len(guides), 1)
        return guides[0].function

    def test_both_picker_screens_precede_commit_and_downstream_verification(self):
        function = self.function()
        events = []
        selected = {'value': 0}
        @contextmanager
        def step(*args, **kwargs):
            events.append(('step-start',))
            yield
            events.append(('screenshot', selected['value']))
        def until(key, predicate, count):
            selected['value'] = 0 if key == 'up' else 1
            self.assertTrue(predicate({'selected_item': selected}))
        camera = SimpleNamespace(menu=lambda: {'selected_item': selected}, until=until,
            press=lambda key: events.append(('commit', selected['value'])))
        camera.verify_option = lambda item, value, verify: (
            events.append(('verify', value)), verify(camera, SimpleNamespace(step=step)))
        with patch.dict(function.__globals__, {
                '_verify': lambda camera, guide, enabled: events.append(('result', enabled)),
                'select_reference': lambda camera, reference: dict(style='stock'),
                'open_value': lambda camera, reference, **options: None}):
            function(camera, SimpleNamespace(step=step))
        for enabled in (0, 1):
            commit = events.index(('commit', enabled))
            self.assertEqual(events[commit-1], ('screenshot', enabled))
            self.assertEqual(events[commit+1:commit+3], [('verify', enabled), ('result', enabled)])

    def test_saved_false_default_and_explicit_true_are_distinct(self):
        saved = self.function().__globals__['_saved']
        for data, enabled, expected in ((b'{"dev_tools":{}}', 0, True),
                                        (b'{"dev_tools":{"build_overlay":true}}', 1, True),
                                        (b'{"dev_tools":{"build_overlay":true}}', 0, False)):
            camera = SimpleNamespace(card_file=lambda path: data)
            self.assertEqual(saved(camera, enabled), expected)


if __name__ == '__main__':
    unittest.main()
