"""Host test of FOCUS BKT's plan: the frames READY shows and the run takes, from its first position to its last, with
no move a lens may ignore."""
import ctypes
from pathlib import Path
import unittest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]
INFINITY = -9   # XF23mmF1.4 R
MOVE_MIN = 10   # it stayed where it was for 5 units (kits 90b and 90c)


class Plan(ctypes.Structure):
    _fields_ = [('first', ctypes.c_int), ('last', ctypes.c_int), ('frames', ctypes.c_int)]


def library():
    obj = HostObject(MOD / 'move.c', ('-fPIC', '-Wall', '-Wextra'), optional_warnings=False)
    lib = ctypes.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink('focus-bkt-move', (obj,)))))
    for name in ('FocusBkt_planTo', 'FocusBkt_planManual', 'FocusBkt_planAuto'):
        getattr(lib, name).restype = Plan
    return lib


class Planned(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = library()

    def manual(self, position, infinity, step, frames):
        return self.lib.FocusBkt_planManual(position, infinity, step, frames)

    def auto(self, position, start, depth, most=100):
        return self.lib.FocusBkt_planAuto(position, start, depth, most)

    def positions(self, plan, off=0):
        """Where the lens stands for each frame when each move lands `off` units beyond its target."""
        positions = [plan.first]
        while len(positions) < plan.frames:
            change = self.lib.FocusBkt_move(ctypes.byref(plan), len(positions), positions[-1])
            self.assertGreaterEqual(abs(change), MOVE_MIN, positions)
            positions.append(positions[-1] + change + (off if change > 0 else -off))
        return positions

    def spread(self, plan):
        """The positions of a plan, checked: from its first to its last, evenly, none closer than a lens can move."""
        positions = self.positions(plan)
        gaps = [abs(b - a) for a, b in zip(positions, positions[1:])]
        self.assertEqual(positions[0], plan.first)
        if gaps:
            self.assertEqual(positions[-1], plan.last)
            self.assertLessEqual(max(gaps) - min(gaps), 1, positions)
        return positions

    def test_manual_takes_its_steps(self):
        for step in range(1, 11):
            units = 5 * step + 5
            self.assertEqual(self.spread(self.manual(700, INFINITY, step, 10)), [700 - units * k for k in range(10)])
        self.assertEqual(self.manual(700, INFINITY, 5, 1).frames, 1)
        self.assertEqual(self.positions(self.manual(3749 + 500, 3749, 9, 11))[1], 3749 + 450)  # XF70-300 at 70 mm

    def test_manual_ends_at_infinity(self):
        # 3 to 9 units from infinity: the lens may stay, so one frame, not two in one place.
        for left in range(MOVE_MIN):
            self.assertEqual(self.manual(INFINITY + left, INFINITY, 5, 10).frames, 1, left)
        self.assertEqual(self.manual(INFINITY - 14, INFINITY, 5, 10).frames, 1)     # past infinity
        # The 2026-12-01 re-check started at 52 with STEP 5 (30 units).
        self.assertEqual(self.spread(self.manual(52, INFINITY, 5, 10)), [52, 32, 11, -9])
        for left in range(MOVE_MIN, 400):
            for step in (1, 5, 10):
                plan = self.manual(INFINITY + left, INFINITY, step, 100)
                self.assertEqual(self.spread(plan)[-1], INFINITY)
                self.assertLessEqual(left / (plan.frames - 1), max(5 * step + 5, 2 * MOVE_MIN - 1))

    def test_auto_spans_the_two_points(self):
        self.assertEqual(self.lib.FocusBkt_fallbackDepth(140), 45)      # kit 105b: 45 units at F1.4
        self.assertEqual(self.lib.FocusBkt_fallbackDepth(280), 90)
        # Kit 105b: 800 units at F1.4 with a 45-unit depth of field: 24 units apart at most, 35 frames.
        self.assertEqual(self.auto(0, 800, 45).frames, 35)
        self.assertEqual(self.auto(800, 0, 45).frames, 35)              # either point may be the nearer
        self.assertEqual(self.auto(0, 800, 0).frames, 81)               # no depth of field: the smallest move
        self.assertEqual(self.auto(100, 100, 45).frames, 1)
        self.assertEqual(self.auto(5000, 0, 10).frames, 100)
        for start, position in ((800, 0), (0, 800), (52, -9), (-9, 52)):
            positions = self.spread(self.auto(position, start, 45))
            self.assertEqual((positions[0], positions[-1]), (position, start))
            self.assertLessEqual(max(abs(b - a) for a, b in zip(positions, positions[1:])), 45 * 55 // 100)

    def test_auto_points_closer_than_a_move(self):
        for depth in (0, 18, 45, 90):
            for span in range(3, 20):
                for start in (500 + span, 500 - span):
                    plan = self.auto(500, start, depth)
                    self.assertEqual(plan.frames, 1 if span < MOVE_MIN else 2, span)
                    self.spread(plan)

    def test_auto_follows_the_ring(self):
        """READY shows the plan a press takes: turning the ring changes its frames, not its spacing."""
        self.assertEqual([self.auto(position, 800, 45).frames for position in (500, 700, 100)], [14, 6, 31])

    def test_a_lens_off_its_target(self):
        """What a lens lands beyond or short of each target by does not add up."""
        for plan in (self.manual(700, INFINITY, 5, 20), self.auto(0, 800, 45), self.auto(800, 0, 90)):
            for off in range(-4, 5):
                self.assertEqual(abs(self.positions(plan, off)[-1] - plan.last), abs(off))
        self.positions(self.manual(700, INFINITY, 1, 40), 4)    # the least spacing: still moves the lens makes

    def test_step_shown(self):
        step = lambda plan: self.lib.FocusBkt_stepOf(ctypes.byref(plan))
        self.assertEqual([step(self.manual(700, INFINITY, n, 10)) for n in range(1, 11)], list(range(1, 11)))
        self.assertEqual(step(self.auto(0, 800, 45)), 4)        # 23.5 units apart
        self.assertEqual(step(self.auto(100, 100, 45)), 1)


if __name__ == '__main__':
    unittest.main()
