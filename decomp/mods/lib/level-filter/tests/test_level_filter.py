"""The level's median and magnitude check against plain Python, on the host."""
import ctypes as c
import itertools
from decimal import ROUND_HALF_UP, Decimal
from pathlib import Path

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]


@pytest.fixture(scope='module')
def lib():
    flags = ('-fPIC', '-std=gnu99', '-Wall', '-Wextra', '-Werror')
    source = HostObject(LIB / 'filter.c', flags, (LIB / 'include',), optional_warnings=False)
    library = c.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink('level_filter', (source,)))))
    library.FM_LevelFilter_magnitudeInRange.restype = c.c_bool
    library.FM_LevelFilter_magnitudeInRange.argtypes = (c.c_uint32,) * 3
    return library


def test_each_axis_gets_its_own_median(lib):
    values = (-32768, -1024, -1, 0, 1, 1024, 32767)
    # Reversing x would give z the same median on every input.
    shift = dict(zip(values, values[1:] + values[:1]))
    axis = c.c_int16 * 3
    for x in itertools.product(values, repeat=3):
        y, z = [-(v + 1) for v in x], [shift[v] for v in x]
        out = (c.c_int32 * 3)()
        lib.FM_LevelFilter_medians(axis(*x), axis(*y), axis(*z), out)
        assert list(out) == [sorted(axis_values)[1] for axis_values in (x, y, z)]


@pytest.mark.parametrize('low,high', [(0, 0), (0, 10), (10, 10), (800, 1200), (900, 1100), (2550, 2550)])
def test_the_magnitude_check_is_the_rounded_square_root(lib, low, high):
    sums = {0, 1, 2, 3 * 32768 ** 2}
    for bound in (low, high):
        for edge in (bound * bound - bound, bound * bound, bound * bound + bound):
            sums.update(range(max(edge - 3, 0), edge + 4))
    for square_sum in sums:
        rounded = int(Decimal(square_sum).sqrt().to_integral_value(ROUND_HALF_UP))
        assert lib.FM_LevelFilter_magnitudeInRange(square_sum, low, high) == (low <= rounded <= high), square_sum
