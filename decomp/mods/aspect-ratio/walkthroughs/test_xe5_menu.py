"""The X-E5 ASPECT RATIO guide's CUSTOM WIDTH / HEIGHT choices: every step, both wraps, few choices."""
import importlib.util
from pathlib import Path
import unittest


spec = importlib.util.spec_from_file_location('xe5_menu_walkthrough', Path(__file__).with_name('xe5_menu.py'))
xe5_menu = importlib.util.module_from_spec(spec)
spec.loader.exec_module(xe5_menu)

STEPS = (-1000, -100, -10, -1, 0, 1, 10, 100, 1000)


def walk(start, indexes):
    """The values custom_sides.c's side_option commits for these option indexes, from `start`."""
    values = [start]
    for index in indexes:
        values.append((values[-1] - 1 + STEPS[index]) % 9999 + 1)
    return values


class CustomSideStepsTests(unittest.TestCase):
    def test_every_step_is_chosen_over_both_sides(self):
        self.assertEqual({index for side in xe5_menu.SIDE_STEPS for index in side}, set(range(9)))

    def test_the_sides_end_at_the_230_101_proportion_the_guide_checks_next(self):
        width, height = xe5_menu.SIDE_STEPS
        self.assertEqual(walk(220, width)[-1], 230)
        self.assertEqual(walk(100, height)[-1], 101)

    def test_each_side_wraps(self):
        width, height = xe5_menu.SIDE_STEPS
        # 2.20 - 10.00 wraps to 92.19 and back; 1.00 - 1.00 wraps to 99.99 and + 0.01 to 0.01.
        self.assertIn(9219, walk(220, width))
        self.assertIn(9999, walk(100, height))
        self.assertIn(1, walk(100, height))

    def test_the_guide_makes_at_most_eleven_custom_choices(self):
        # A choice costs about 4.5 guest seconds (1.3 G instructions) of menu settling; twenty of them
        # took the guide over its 1800-CPU-second limit on a loaded machine (2026-12-29).
        self.assertLessEqual(sum(map(len, xe5_menu.SIDE_STEPS)), 11)


if __name__ == '__main__':
    unittest.main()
