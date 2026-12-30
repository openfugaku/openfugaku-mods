"""Host policy arbitration; ARM report publication is in test_meter.py."""
import ctypes
from pathlib import Path
import unittest

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[5]
LIBRARY = Path(__file__).resolve().parents[1]
COMPILE_FLAGS = ("-fPIC", "-Wall", "-Wextra", "-Werror")
INCLUDES = (HostHeader("x70mod.h", "#define X70_SHARED\n#define FM_CORE1_DISPATCH(function) _Static_assert(1, #function)\n"),
            (LIBRARY / "include").relative_to(ROOT))


class Sample(ctypes.Structure):
    _fields_ = [('luma', ctypes.POINTER(ctypes.c_short)),
                ('baseline', ctypes.c_int), ('origin', ctypes.c_int),
                ('stock', ctypes.c_int), ('mode', ctypes.c_uint),
                ('stage', ctypes.c_uint), ('reset', ctypes.c_int), ('shift',ctypes.c_int)]


class Result(ctypes.Structure):
    _fields_ = [('value', ctypes.c_int), ('detail', ctypes.c_float * 8)]


Active = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_uint)
Replace = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.POINTER(Sample), ctypes.POINTER(Result))
SelectionFlags = ctypes.CFUNCTYPE(ctypes.c_uint)
OverFaces = ctypes.CFUNCTYPE(ctypes.c_int)


class Policy(ctypes.Structure):
    _fields_ = [('priority', ctypes.c_int), ('active', Active), ('replace', Replace),
                ('selection_flags', SelectionFlags), ('over_faces', OverFaces)]


class Policies(unittest.TestCase):
    def setUp(self):
        # Each loaded inode has fresh registration state; production has no
        # reset API because it registers only before calculation begins.
        source = (LIBRARY / "policy.c").relative_to(ROOT)
        objects = (HostObject(source, COMPILE_FLAGS, INCLUDES, optional_warnings=False),)
        library = HostBuilder(ROOT, cc="cc").build_library(
            HostLink(f"metering-policy-{self._testMethodName}", objects)
        )
        self.lib = ctypes.CDLL(str(library))
        self.lib.metering_register_policy.argtypes = (ctypes.POINTER(Policy),)
        self.lib.metering_needs_grid.argtypes = (ctypes.c_uint,)
        self.lib.metering_selection_flags.restype = ctypes.c_uint
        self.lib.metering_evaluate.argtypes = (ctypes.POINTER(Sample), ctypes.POINTER(Result))
        self.grid = (ctypes.c_short * 256)(*range(256))
        self.sample = Sample(self.grid, 500, 500, 550, 0x100)
        self.policies = []

    def register(self, priority, callback, active=lambda mode: 1, selection_flags=None, over_faces=None):
        selected = SelectionFlags(selection_flags) if selection_flags else SelectionFlags()
        policy = Policy(priority, Active(active), Replace(callback), selected,
                        OverFaces(over_faces) if over_faces else OverFaces())
        self.policies.append(policy)
        return self.lib.metering_register_policy(ctypes.byref(policy))

    def test_selection_flags_are_optional_masked_and_combined(self):
        self.assertEqual(self.lib.metering_selection_flags(), 0)
        self.assertEqual(self.register(1, lambda s, r: 0, selection_flags=lambda: 0x101), 1)
        self.assertEqual(self.register(2, lambda s, r: 0, selection_flags=lambda: 0x2ff), 1)
        self.assertEqual(self.lib.metering_selection_flags(), 0x300)
        self.assertEqual(self.register(3, lambda s, r: 0), 1)
        self.assertEqual(self.lib.metering_selection_flags(), 0x300)

    def test_one_policy_in_force_is_enough_to_decide_over_faces(self):
        self.assertEqual(self.register(1, lambda s, r: 0), 1)
        self.assertEqual(self.lib.metering_over_faces(), 0)
        answer = [0]
        self.assertEqual(self.register(2, lambda s, r: 0, over_faces=lambda: answer[0]), 1)
        self.assertEqual(self.lib.metering_over_faces(), 0)
        answer[0] = 1
        self.assertEqual(self.lib.metering_over_faces(), 1)

    def test_ineligible_mode_needs_no_grid_or_replacement_work(self):
        calls = []
        self.assertEqual(self.register(1, lambda s,r: calls.append(1) or 1,
                                       active=lambda mode: mode == 0x100), 1)
        self.assertEqual(self.lib.metering_needs_grid(0), 0)
        self.assertEqual(self.lib.metering_needs_grid(0x100), 1)
        self.sample.mode = 0
        result = Result(123)
        self.assertEqual(self.lib.metering_evaluate(self.sample, result), 0)
        self.assertEqual(result.value, 123)
        self.assertEqual(calls, [])

    def test_second_policy_precedes_gr_and_declines_to_gr(self):
        calls = []
        inputs = []

        def gr(sample, result):
            calls.append('gr')
            inputs.append((list(sample.contents.luma[:256]), sample.contents.baseline,
                           sample.contents.origin, sample.contents.stock,
                           list(result.contents.detail)))
            result.contents.value = 730
            return 1

        def raw(sample, result):
            calls.append('raw')
            result.contents.detail[0] = 999
            result.contents.value = 810
            return sample.contents.mode == 0x100

        self.assertEqual(self.register(0, gr), 1)
        self.assertEqual(self.register(100, raw), 1)
        result = Result()
        self.assertEqual(self.lib.metering_evaluate(self.sample, result), 1)
        self.assertEqual((result.value, calls), (810, ['raw']))
        self.sample.mode = 0
        calls.clear()
        self.assertEqual(self.lib.metering_evaluate(self.sample, result), 1)
        self.assertEqual((result.value, calls), (730, ['raw', 'gr']))
        self.assertEqual(inputs, [(list(range(256)), 500, 500, 550, [0] * 8)])

    def test_no_policy_or_all_declining_preserves_output(self):
        result = Result(123)
        self.assertEqual(self.lib.metering_evaluate(self.sample, result), 0)
        self.assertEqual(self.register(1, lambda s, r: 0), 1)
        self.assertEqual(self.lib.metering_evaluate(self.sample, result), 0)
        self.assertEqual(result.value, 123)
        self.assertEqual(self.lib.metering_evaluate(None, result), 0)
        self.sample.luma = None
        self.assertEqual(self.lib.metering_evaluate(self.sample, result), 0)

    def test_registration_is_idempotent_bounded_and_unambiguous(self):
        self.assertEqual(self.lib.metering_register_policy(None), 0)
        invalid = Policy()
        self.assertEqual(self.lib.metering_register_policy(invalid), 0)
        self.assertEqual(self.register(0, lambda s, r: 0), 1)
        self.assertEqual(self.lib.metering_register_policy(self.policies[0]), 1)
        self.assertEqual(self.register(0, lambda s, r: 0), 0)
        for priority in range(1, 8):
            self.assertEqual(self.register(priority, lambda s, r: 0), 1)
        self.assertEqual(self.register(8, lambda s, r: 0), 0)

    def test_shared_result_saturates_to_report_representation(self):
        value = [40000]

        def replace(sample, result):
            result.contents.value = value[0]
            return 1

        self.register(0, replace)
        result = Result()
        for source, expected in ((40000, 32767), (-40000, -32768), (123, 123)):
            value[0] = source
            self.assertEqual(self.lib.metering_evaluate(self.sample, result), 1)
            self.assertEqual(result.value, expected)


if __name__ == '__main__':
    unittest.main(verbosity=2)
