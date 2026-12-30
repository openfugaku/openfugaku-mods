"""A debounced contact is insufficient until the detector consumes its pose."""
from pathlib import Path
from types import SimpleNamespace
import unittest

from fujimod.walkthroughs import discover

TICKS = 12_000_000


class LongPressTests(unittest.TestCase):
    def helper(self, name):
        capture = next(item.function for item in discover(Path(__file__).parent) if item.name == 'capture')
        return capture.__globals__[name]

    def camera(self, enabled, fire_at=1.5):
        held, events, words = set(), [], dict(report_scan_contacts=0, report_enabled=int(enabled),
                                              report_loading=0, report_phase=0, report_visible=0)
        board = SimpleNamespace(virtual_ticks=0)
        def contacts():
            return int('delete_button' in held) | (int('disp_back_button' in held) << 1)
        def advance_to(tick):
            if enabled and 'delete_button' in held and board.virtual_ticks < fire_at*TICKS <= tick:
                words['report_phase'] = 1
            board.virtual_ticks = max(board.virtual_ticks, tick)
        def wait_until(predicate, description, *, seconds, until_tick=None):
            if until_tick is not None:
                advance_to(until_tick)
            elif not predicate() and description == 'bug-report detector scanner pass':
                events.append(('detector', contacts()))
                words['report_scan_contacts'] = contacts()
            elif not predicate() and description == 'bug report at the hold deadline':
                advance_to(round(fire_at*TICKS))
            elif not predicate() and description == 'report after the long press':
                words['report_visible'] = 1
            self.assertTrue(predicate(), description)
        def set_input(key, state, *, edge):
            (held.add if state == 'pressed' else held.remove)(key)
            events.append((key, edge))
        return SimpleNamespace(catalog=SimpleNamespace(data=dict(body_id='x70'), firmware_id='x70-110'), set_input=set_input, wait_until=wait_until, word=words.__getitem__,
            control_position=lambda key: 'pressed' if key in held else 'released', board=board,
            advance=lambda count: self.fail('A fixed instruction continuation was used')), events, held

    def test_every_edge_waits_for_the_detector_even_when_disabled(self):
        long_press = self.helper('long_press')
        for enabled in (False, True):
            camera, events, held = self.camera(enabled)
            long_press(camera, 2)
            self.assertEqual([event[1] for event in events if event[0] == 'detector'], [1, 0])
            self.assertEqual(camera.board.virtual_ticks, 2*TICKS)
            self.assertFalse(held)

    def test_an_early_request_fails(self):
        long_press = self.helper('long_press')
        camera, _, _ = self.camera(True, fire_at=1)
        with self.assertRaisesRegex(AssertionError, 'before its hold deadline'):
            long_press(camera)


if __name__ == '__main__':
    unittest.main()
