"""Pure maintained C exposure planning; no device, UI or AE substitution."""
import ctypes as c
import unittest

from decomp.mods.software_nd.tests.software_nd_host import load_library

CANDIDATES = 21
MAX_STOPS = CANDIDATES - 1


class Shutter(c.Structure):
    _fields_ = [(name, c.c_int) for name in ('step', 'nominal_tv', 'actual_tv')]


class Exposure(c.Structure):
    _fields_ = [('generation', c.c_uint), ('stops', c.c_uint)] + [
        (name, c.c_int) for name in ('step', 'nominal_tv', 'actual_tv', 'aggregate_tv', 'quantization_error')]


class Feedback(c.Structure):
    _fields_ = [(name, c.c_uint) for name in ('available', 'generation', 'feedback_generation')] + [
        ('status', c.c_int), ('residual', c.c_int)]


def load_planner():
    lib = load_library('planner', includes=('.',))
    lib.software_nd_plan_shutter.argtypes = (c.POINTER(Shutter), c.c_uint, c.c_int, c.c_uint,
                                           c.c_uint, c.POINTER(Exposure))
    lib.software_nd_choose_auto.argtypes = (c.POINTER(Feedback), c.c_uint, c.c_int, c.POINTER(c.c_uint))
    return lib


class PlannerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_planner()

    def setUp(self):
        self.exposure = Exposure()
        # Selected native X70 lookup rows, cited in software-nd-tracing.md;
        # this fixture establishes planner arithmetic, not table completeness.
        self.shutters = (Shutter * 10)(*[Shutter(*row) for row in (
            (28, 0, 0), (31, 100, 100), (34, 200, 200), (37, 300, 300), (40, 400, 391),
            (44, 500, 491), (47, 600, 591), (50, 700, 691), (74, 1500, 1488),
            # Synthetic range endpoint exercises the expanded 20-stop bound.
            (100, 2000, 2000))])

    def plan(self, logical, stops):
        return self.lib.software_nd_plan_shutter(self.shutters, len(self.shutters), logical, stops, 7, self.exposure)

    def test_all_strengths_preserve_logical_time_and_report_actual_aggregate(self):
        for stops, step, actual in ((0, 28, 0), (1, 31, 100), (2, 34, 200), (3, 37, 300), (4, 40, 391)):
            with self.subTest(stops=stops):
                self.assertEqual(self.plan(0, stops), 0)
                self.assertEqual((self.exposure.stops, self.exposure.step), (stops, step))
                self.assertEqual(self.exposure.actual_tv, actual)
                self.assertEqual(self.exposure.aggregate_tv, actual - stops * 100)
                self.assertEqual(self.exposure.quantization_error, actual - stops * 100)
                self.assertEqual(self.exposure.generation, 7)

    def test_internal_maximum_stop_count_is_plannable(self):
        self.assertEqual(self.plan(0, MAX_STOPS), 0)
        self.assertEqual(self.exposure.stops, MAX_STOPS)
        self.assertEqual(self.exposure.step, 100)

    def test_shutter_lookup_does_not_assume_three_indices_per_stop(self):
        self.assertEqual(self.plan(391, 1), 0)
        self.assertEqual(self.exposure.step, 44)  # Native 1/15 ->1/30; step40+3 would be wrong.
        self.assertEqual(self.exposure.aggregate_tv, 391)

    def test_sensor_limits_and_quantization_holes_refuse_without_mutating_output(self):
        before = bytes(self.exposure)
        for logical, stops in ((-500, 4), (2100, 0), (691, 4)):
            self.assertEqual(self.plan(logical, stops), -34)
            self.assertEqual(bytes(self.exposure), before)
        self.assertEqual(self.plan(-400, 4), 0)
        self.assertEqual(self.exposure.stops, 4)

    def test_invalid_input_and_unsorted_native_values_refuse(self):
        self.assertEqual(self.plan(0, CANDIDATES), -22)
        self.assertEqual(self.plan(-32769, 1), -22)
        self.shutters[1].actual_tv = -1
        self.assertEqual(self.plan(0, 1), -22)

    def choose(self, residuals, manual=0, statuses=None):
        statuses = statuses or [0] * len(residuals)
        candidates = (Feedback * CANDIDATES)()
        for index, (status, residual) in enumerate(zip(statuses, residuals)):
            candidates[index] = Feedback(1, 7, 7, status, residual)
        result = c.c_uint(99)
        status = self.lib.software_nd_choose_auto(candidates, 7, manual, result)
        return status, result.value, candidates

    def test_auto_uses_native_manual_residual_even_when_status_is_just(self):
        status, stops, _ = self.choose([245, 152, 44, -71, -188], manual=1)
        self.assertEqual((status, stops), (0, 2))
        status, stops, _ = self.choose([245, 152, 44, -71, -188])
        self.assertEqual((status, stops), (0, 3))

    def test_auto_lower_strength_ties_and_overexposed_limit(self):
        self.assertEqual(self.choose([10, -10, -100, -200, -300], manual=1)[:2], (0, 0))
        self.assertEqual(self.choose([300, 300, 245, 152, 44])[:2], (-34, 99))
        self.assertEqual(self.choose([-300] * 5, manual=1)[:2], (0, 0))
        self.assertEqual(self.choose([17, 16, 0, -100, -200])[:2], (0, 1))

    def test_auto_stale_generation_and_impossible_result_do_not_become_ready(self):
        _, _, candidates = self.choose([0] * 5)
        result = c.c_uint(99)
        candidates[4].feedback_generation = 6
        self.assertEqual(self.lib.software_nd_choose_auto(candidates, 7, 0, result), 1)
        self.assertEqual(result.value, 99)
        candidates[4].available = 0
        candidates[0].status = 3
        candidates[1].status = 2
        self.assertEqual(self.lib.software_nd_choose_auto(candidates, 7, 0, result), 0)
        self.assertEqual(result.value, 2)
        candidates[2].status = 4
        self.assertEqual(self.lib.software_nd_choose_auto(candidates, 7, 0, result), -22)


class MeteredTests(unittest.TestCase):
    """AUTO from one reading of the scene. ISO 200, 1 s: excess is Bv + 600 - Av."""
    @classmethod
    def setUpClass(cls):
        cls.lib = load_planner()

    def choose(self, excess, *, manual, before=0, mask=(1 << CANDIDATES) - 1):
        return self.lib.software_nd_choose_metered(excess, mask, manual, before)

    def test_shutter_priority_uses_as_little_nd_as_the_lens_allows(self):
        self.assertEqual([self.choose(excess, manual=0) for excess in (-300, 0, 100, 200, 300, 400, 900)],
                         [0, 0, 1, 2, 3, 4, 9])

    def test_manual_takes_the_nearest_strength_for_the_set_aperture(self):
        self.assertEqual([self.choose(excess, manual=1) for excess in (-300, 60, 140, 310, 400)], [0, 1, 1, 3, 4])

    def test_only_possible_strengths_and_the_strongest_when_all_are_too_bright(self):
        self.assertEqual(self.choose(400, manual=0, mask=0b00111), 2)
        self.assertEqual(self.choose(5000, manual=0), CANDIDATES - 1)

    def test_a_wavering_reading_keeps_the_present_choice(self):
        self.assertEqual(self.choose(225, manual=0, before=2), 2)
        self.assertEqual(self.choose(225, manual=0, before=0), 3)

    def test_a_tv_as_milliseconds(self):
        # A parabola stands for the power of two: within 1/100 stop, then whole milliseconds.
        for tv in range(-500, 1000):
            exact = 1000 / 2 ** (tv / 100)
            self.assertLessEqual(abs(self.lib.software_nd_tv_ms(tv) - exact), .5 + exact * (2 ** .01 - 1), tv)


if __name__ == '__main__':
    unittest.main()
