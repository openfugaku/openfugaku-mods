"""Reject a flag-only focus check and exercise the stock path through native input."""
from importlib import import_module
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import numpy as np

oracle = import_module('decomp.mods.controls.walkthroughs.focus_check')


class FocusPixelsTests(unittest.TestCase):
    def test_unchanged_scene_cannot_qualify_focus_check(self):
        y, x = np.indices((480, 720))
        normal = np.stack(((x//24 % 2)*200, (y//20 % 2)*200, (x+y) % 256), axis=2).astype(np.uint8)
        expected = oracle.expected_focus(normal)
        with self.assertRaisesRegex(AssertionError, 'Published scene differs'):
            oracle.assert_pixels(normal, expected)
        oracle.assert_pixels(expected, expected)
        with self.assertRaisesRegex(AssertionError, 'Published scene differs'):
            oracle.assert_pixels(expected, normal)

    def test_return_waits_for_the_new_image_instead_of_accepting_the_prior_zoom(self):
        from types import SimpleNamespace
        normal = np.zeros((480, 720, 3), dtype=np.uint8)
        zoom = np.full_like(normal, 100)
        def wait(predicate, description):
            self.assertFalse(predicate(), 'A cleared flag cannot admit the preceding zoomed pixels')
            self.assertTrue(predicate(), 'The newly displayed full frame must qualify')
        with patch.object(oracle, 'shooting_frame', side_effect=[zoom, normal, normal]):
            oracle.wait_for_pixels(SimpleNamespace(wait_until=wait), normal, 'Restored full view')


@unittest.skipUnless(os.environ.get('X70_CONTROLS_FOCUS_BUILD'),
                     'Set X70_CONTROLS_FOCUS_BUILD to the complete end-user image for the native regression')
class NativeFocusCheckTests(unittest.TestCase):
    def test_stock_assignment_magnifies_and_restores_acknowledged_scanout(self):
        import subprocess
        import sys
        from tools.walkthroughs.inventory import Inventory
        build = Path(os.environ['X70_CONTROLS_FOCUS_BUILD']).resolve()
        inventory = Inventory(build)
        self.assertEqual(inventory.manifest['mode'], 'image')
        root = Path(__file__).resolve().parents[1] / 'out/tests/focus-check'
        root.mkdir(parents=True, exist_ok=True)
        temporary = tempfile.TemporaryDirectory(dir=root)
        self.addCleanup(temporary.cleanup)
        output = Path(os.environ['X70_CONTROLS_FOCUS_OUTPUT']) if os.environ.get('X70_CONTROLS_FOCUS_OUTPUT') else Path(temporary.name) / 'guide'
        name = 'controls/unlocked/command_control_press_stock'
        result = subprocess.run([sys.executable, '-m', 'tools.walkthroughs', 'run',
            '--target', inventory.manifest['target'], '--build', str(build), '--out', str(output),
            '--only', name, '--jobs', '1'], capture_output=True, text=True)
        path = output/name/'guide.json'
        self.assertTrue(path.is_file(), result.stdout+'\n'+result.stderr)
        report = json.loads(path.read_text())
        self.assertTrue(report['passed'])
        self.assertEqual(report['execution']['execution_mode'], 'strict')
        self.assertTrue(report['option_checks'], 'STOCK needs native commit and illustrated postconditions')
        self.assertGreaterEqual(len(report['steps']), 7)
