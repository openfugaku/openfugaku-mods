"""Prevent picker illustrations moving after acceptance; no native claim here."""
from contextlib import contextmanager, nullcontext
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from fujimod.walkthroughs import discover


class PickerEvidenceTests(unittest.TestCase):
    def test_disabled_and_enabled_picker_images_exist_before_their_commits(self):
        function = next(item.function for item in discover(Path(__file__).resolve().parent)
                        if item.name == 'capture')
        events = []
        state = dict(enabled=1, selected=1, picker=False)
        @contextmanager
        def step(*args, **kwargs):
            yield
            events.append(('image', state['picker'], state['selected']))
        def press(key, **kwargs):
            if key == 'up': state['selected'] = 0
            elif key == 'down': state['selected'] = 1
            elif key == 'menu':
                events.append(('commit', state['selected']))
                state['enabled'] = state['selected']; state['picker'] = False
        def select(reference):
            state['picker'] = False; events.append(('select-row',))
        def open_item(reference):
            state['picker'] = True
        guide = SimpleNamespace(step=step, fixture=lambda description: nullcontext(),
                                report={'fixtures': []})
        camera = SimpleNamespace(board=None, word=lambda name: state['enabled'],
            select_menu_item=select, open_menu_item=open_item, press=press,
            menu=lambda: {'selected_item': {'value': state['selected']}},
            verify_option=lambda item, value, verify: events.append(('verification', value)))
        # DISP/BACK's press-time check has its own native walkthrough steps.
        with patch.dict(function.__globals__, {'usb_debug_value': lambda camera: 0,
                                               'back_acts_on_press': lambda camera, guide, item: None}):
            function(camera, guide)
        self.assertEqual(events.count(('select-row',)), 2)
        for value in (0, 1):
            commit = events.index(('commit', value))
            self.assertEqual(events[commit-1], ('image', True, value))
            self.assertEqual(events[commit+1], ('verification', value))


if __name__ == '__main__':
    unittest.main()
