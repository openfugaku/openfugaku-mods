"""Guides hold the same delete button the built shortcut uses (#3053)."""
from pathlib import Path
from types import SimpleNamespace
import unittest

from fujimod.walkthroughs import discover


class ShortcutButtonTests(unittest.TestCase):
    def helper(self, name):
        capture = next(item.function for item in discover(Path(__file__).parent) if item.name == 'capture')
        return capture.__globals__[name]

    def test_each_body_holds_its_delete_button(self):
        shortcut_of, shortcut_name = self.helper('shortcut_of'), self.helper('shortcut_name')
        # The X-S10's delete button presses DRIVE in shooting: its target names it (delete_control).
        for body, firmware, control in (('x70', 'x70-110', 'delete_button'), ('xe2', 'xe2-411', 'fn2_button'),
                                        ('xe2s', 'xe2s-111', 'fn2_button'), ('xt30', 'xt30-201', 'delete_button'),
                                        ('xs10', 'xs10-311', 'drive_delete_button')):
            with self.subTest(body=body):
                camera = SimpleNamespace(catalog=SimpleNamespace(data=dict(body_id=body), firmware_id=firmware))
                self.assertEqual(shortcut_of(camera), control)
                self.assertEqual(shortcut_name(camera), 'delete button')

    def test_each_body_closes_with_its_disp_back_button(self):
        back_of = self.helper('back_of')
        for body, control in (('x70', 'disp_back_button'), ('xs10', 'display_back_button')):
            with self.subTest(body=body):
                self.assertEqual(back_of(SimpleNamespace(catalog=SimpleNamespace(data=dict(body_id=body)))), control)


if __name__ == '__main__':
    unittest.main()
