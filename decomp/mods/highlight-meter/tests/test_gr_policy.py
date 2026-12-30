"""Portable policy callback, shared by body-specific registration adapters."""
import ctypes
from pathlib import Path
import random
import subprocess

import pytest


class Sample(ctypes.Structure):
    _fields_ = [('luma', ctypes.POINTER(ctypes.c_short)),
                ('baseline', ctypes.c_int), ('origin', ctypes.c_int),
                ('stock', ctypes.c_int), ('mode', ctypes.c_uint),
                ('stage', ctypes.c_uint), ('reset', ctypes.c_int), ('shift', ctypes.c_int)]


class Result(ctypes.Structure):
    _fields_ = [('value', ctypes.c_int), ('detail', ctypes.c_float * 8)]


@pytest.fixture(scope='module')
def policy(tmp_path_factory):
    source = Path(__file__).resolve().parents[1]
    output = tmp_path_factory.mktemp('gr-policy') / 'policy.so'
    subprocess.run(['cc', '-shared', '-fPIC', '-O2', '-ffp-contract=off',
        '-Wall', '-Wextra', '-Werror', '-I' + str(source.parent / 'lib/metering/include'),
        '-I' + str(source.parent / 'lib/photometry-choices/include'),
        str(source / 'gr.c'), str(source / 'gr_policy.c'), '-o', str(output)], check=True)
    lib = ctypes.CDLL(str(output))
    lib.highlight_gr_policy_active.argtypes = (ctypes.c_uint,)
    lib.highlight_gr_policy_replace.argtypes = (ctypes.POINTER(Sample), ctypes.POINTER(Result))
    lib.highlight_gr_meter.argtypes = (ctypes.POINTER(ctypes.c_short), ctypes.c_int,
                                      ctypes.c_int, ctypes.POINTER(ctypes.c_float))
    lib.highlight_gr_meter.restype = ctypes.c_int
    return lib


@pytest.mark.parametrize('mode', [0, 1, 2, 3, 0x200, 0x203])
def test_declined_selection_leaves_result_unchanged(policy, mode):
    grid = (ctypes.c_short * 256)(*([500] * 256))
    sample = Sample(grid, 500, 500, 600, mode, 0, 0, 0)
    result = Result(777, (ctypes.c_float * 8)(*range(8)))
    before = bytes(result)
    assert policy.highlight_gr_policy_active(mode) == 0
    assert policy.highlight_gr_policy_replace(ctypes.byref(sample), ctypes.byref(result)) == 0
    assert bytes(result) == before


def test_shared_callback_preserves_gr_output_and_all_diagnostics(policy):
    rng = random.Random(0x475250)
    for _ in range(500):
        grid = (ctypes.c_short * 256)(*(rng.randint(-32768, 32767) for _ in range(256)))
        baseline, origin = rng.randint(-10000, 10000), rng.randint(-10000, 10000)
        raw_detail = (ctypes.c_float * 8)()
        expected = policy.highlight_gr_meter(grid, baseline, origin, raw_detail)
        # Both stages retain the existing callback's behavior. The adapter is
        # responsible for supplying the correct stage, grid and reference frame.
        for stage in (0, 1):
            sample = Sample(grid, baseline, origin, 123, 0x100 | rng.randrange(4), stage, 0, 0)
            result = Result()
            assert policy.highlight_gr_policy_active(sample.mode) == 1
            assert policy.highlight_gr_policy_replace(ctypes.byref(sample), ctypes.byref(result)) == 1
            assert result.value == expected
            assert bytes(result.detail) == bytes(raw_detail)


def test_invalid_borrowed_inputs_decline(policy):
    result = Result(123)
    sample = Sample(None, 0, 0, 0, 0x100, 0, 0, 0)
    assert policy.highlight_gr_policy_replace(None, ctypes.byref(result)) == 0
    assert policy.highlight_gr_policy_replace(ctypes.byref(sample), ctypes.byref(result)) == 0
    assert policy.highlight_gr_policy_replace(ctypes.byref(sample), None) == 0
    assert result.value == 123
