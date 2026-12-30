"""Which frames a long exposure takes, on the host."""
import ctypes as c
from pathlib import Path

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]


class Timing(c.Structure):
    _fields_ = [(name, c.c_uint) for name in ('duration', 'exposure', 'inside', 'period', 'first_period')]


class Window(c.Structure):
    _fields_ = [('timing', Timing), ('starts', c.POINTER(c.c_uint)), ('capacity', c.c_uint),
                ('first', c.c_uint), ('opened', c.c_uint)]


@pytest.fixture(scope='module')
def lib():
    flags = ('-fPIC', '-std=gnu99', '-Wall', '-Wextra', '-Werror')
    source = HostObject(LIB / 'window.c', flags, (LIB / 'include',), optional_warnings=False)
    return c.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink('burst_window', (source,)))))


def opened(lib, timing, starts, capacity=16):
    window, ring = Window(), (c.c_uint * capacity)()
    window.ring = ring
    lib.FM_BurstWindow_begin(c.byref(window), c.byref(Timing(*timing)), ring, capacity)
    for start in starts:
        lib.FM_BurstWindow_open(c.byref(window), c.c_uint(start))
    return window


def held(lib, window, count):
    return [lib.FM_BurstWindow_holds(c.byref(window), index) for index in range(count)]


def test_every_frame_that_starts_in_the_window_counts(lib):  # X70, in 10 ms ticks
    window = opened(lib, (100, 25, 0, 0, 0), (500, 550, 599, 600))
    assert held(lib, window, 4) == [1, 1, 1, 0]


def test_half_the_exposure_must_lie_inside(lib):  # X-T20, in ms
    window = opened(lib, (1000, 500, 250, 200, 300), (0, 500, 750, 751))
    assert held(lib, window, 4) == [1, 1, 1, 0]


def test_the_clock_may_wrap(lib):
    window = opened(lib, (100, 25, 0, 0, 0), (0xfffffff0, 0x20, 0x54))
    assert held(lib, window, 3) == [1, 1, 0]
    assert lib.FM_BurstWindow_elapsed(c.byref(window), 0x20) == 0x30
    assert lib.FM_BurstWindow_elapsed(c.byref(window), 0x2000) == 100


def test_a_late_second_frame_moves_the_start(lib):
    window = opened(lib, (1000, 125, 62, 200, 300), (0, 900))
    assert (window.first, held(lib, window, 2)) == (600, [1, 1])
    window = opened(lib, (1000, 125, 62, 200, 0), (0, 900))
    assert window.first == 0


def test_the_last_frame_is_known_as_it_starts(lib):
    window = opened(lib, (1000, 125, 62, 200, 300), (0,))
    assert [lib.FM_BurstWindow_isLast(c.byref(window), now) for now in (0, 738, 739)] == [0, 0, 1]


def test_a_frame_without_a_known_start_is_an_error(lib):
    window = opened(lib, (1000, 10, 0, 0, 0), range(0, 60, 10), capacity=4)
    assert held(lib, window, 7) == [-116, -116, 1, 1, 1, 1, -116]


@pytest.mark.parametrize('duration,exposure,fits', [
    (1000, 500, 1), (500, 250, 1), (250, 125, 0), (250, 15, 0), (400, 66, 1)])
def test_an_average_needs_two_frames(lib, duration, exposure, fits):
    assert lib.FM_BurstWindow_fitsTwo(c.byref(Timing(duration, exposure, exposure // 2, 200, 300))) == fits
