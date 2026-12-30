"""Portable arithmetic contracts; no firmware or emulator inputs."""
import ctypes
from pathlib import Path
import random
import subprocess

import pytest


class Detail(ctypes.Structure):
    _fields_ = [(name, ctypes.c_float) for name in ('mean', 'reference')] + [
        ('peaks', ctypes.c_float * 3)] + [(name, ctypes.c_float) for name in (
        'tail', 'floor', 'brightness')]


@pytest.fixture(scope='module')
def meter(tmp_path_factory):
    source = Path(__file__).resolve().parents[1] / 'gr.c'
    output = tmp_path_factory.mktemp('highlight-math') / 'gr.so'
    subprocess.run(['cc', '-shared', '-fPIC', '-O2', '-ffp-contract=off',
                    '-Wall', '-Wextra', '-Werror',
                    '-I' + str(Path(__file__).resolve().parents[2] / 'lib/photometry-choices/include'), str(source), '-o', str(output)], check=True)
    library = ctypes.CDLL(str(output))
    library.highlight_gr_meter.argtypes = (ctypes.POINTER(ctypes.c_short), ctypes.c_int,
                                          ctypes.c_int, ctypes.POINTER(Detail))
    library.highlight_gr_meter.restype = ctypes.c_int

    def calculate(grid, baseline, origin):
        assert len(grid) == 256
        detail = Detail()
        value = library.highlight_gr_meter((ctypes.c_short * 256)(*grid), baseline,
                                           origin, ctypes.byref(detail))
        return value, detail
    return calculate


@pytest.mark.parametrize('level,origin,expected', [(500, 500, 500), (100, 500, 250),
                                                 (2000, 500, 1950)])
def test_uniform_scene_obeys_brightness_floor(meter, level, origin, expected):
    value, detail = meter([level] * 256, level, origin)
    assert value == expected
    assert detail.mean == detail.tail == 0
    assert list(detail.peaks) == [0, 0, 0]


def test_center_highlight_carries_more_weight_than_edge(meter):
    edge, center = [500] * 256, [500] * 256
    edge[0] = center[119] = 2000
    edge_value, edge_detail = meter(edge, 500, 500)
    center_value, center_detail = meter(center, 500, 500)
    assert center_value > edge_value
    assert center_detail.tail == edge_detail.tail
    assert center_detail.peaks[0] == edge_detail.peaks[0]
    assert center_detail.peaks[1] > edge_detail.peaks[1]


def test_common_coordinate_shift_preserves_correction(meter):
    # The same scene represented in different job frames must not acquire a
    # different exposure correction. Allow one centi-EV at signed rounding ties.
    randomizer = random.Random(0x48524d)
    for _ in range(100):
        grid = [randomizer.randint(-1000, 2500) for _ in range(256)]
        shift = randomizer.randint(-2000, 2000)
        original, a = meter(grid, 500, 500)
        translated, b = meter([value + shift for value in grid], 500 + shift, 500 + shift)
        assert abs(translated - shift - original) <= 1
        assert bytes(a) == bytes(b)


def test_exact_tail_threshold_does_not_depend_on_baseline(meter):
    # Mean=-25 centi-EV; the cells above it sum exactly to zero. The second
    # strict comparison must exclude all zero cells and retain only1000.
    # Float accumulation previously included the zero cells at baseline0,
    # returning69, but excluded them at baseline1, returning359 (2.90 EV).
    grid = [-50] * 128 + [-10] * 100 + [0] * 27 + [1000]
    for baseline in range(-500, 501):
        value, detail = meter(grid, baseline, 0)
        assert value == 359, (baseline, value)
        assert detail.tail == pytest.approx((1000 - baseline) / 100, abs=1e-6)
        assert detail.reference == 4.75


def test_baseline_change_preserves_result_for_integer_threshold_ties(meter):
    # Reorderings exercise different peak windows and the accumulation order
    # that used to affect the tail's strict comparison.
    grid = [-50] * 128 + [-10] * 100 + [0] * 27 + [1000]
    rng = random.Random(0x5441494c)
    for _ in range(100):
        rng.shuffle(grid)
        expected = meter(grid, 0, 0)[0]
        for baseline in (-1500, -101, -1, 1, 101, 1500):
            value, _ = meter(grid, baseline, 0)
            assert abs(value - expected) <= 1, (baseline, value, expected)


@pytest.mark.parametrize('low,high', [(0, 1000), (-32768, 32767)])
@pytest.mark.parametrize('baseline', [-500, 0, 500])
def test_empty_second_tail_set_retains_first_threshold(meter, low, high, baseline):
    # The first set contains only equal high cells; no cell exceeds their
    # mean. Retain that first threshold, including at the s16 input limits.
    _, detail = meter([low] * 128 + [high] * 128, baseline, 0)
    assert detail.tail == pytest.approx((high - baseline) / 100)


def test_report_representation_saturates_and_does_not_retain_previous_grid(meter):
    high = meter([32767] * 256, 32767, 32767)[0]
    assert high == 32767
    low = meter([-32768] * 256, -32768, -32768)[0]
    assert low == -32768
    assert meter([500] * 256, 500, 500)[0] == 500
