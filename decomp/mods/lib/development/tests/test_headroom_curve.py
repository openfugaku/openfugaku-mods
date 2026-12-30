"""Display-curve guarantees before either processor adapter encodes it."""
import pytest

from decomp.mods.lib.development.headroom import curve


@pytest.mark.parametrize('widths', [
    [32, 32, 64, 128, 256, 512, 1024, 1024, 1024],
    [64, 64, 128, 256, 512, 512, 512, 1024, 1024],
])
@pytest.mark.parametrize('white', [1000, 4095])
def test_curve_is_bounded_monotone_and_clips_at_white(widths, white):
    points = curve.log_curve(widths, white=white, strength=15)
    assert len(points) == 28
    assert points[0] == 0 and points[-1] == 16383
    assert all(a <= b for a, b in zip(points, points[1:]))
    # Independent Bezier evaluation over every integer input. Once a segment
    # starts above white, all its controls must be at the clipping endpoint.
    start, previous = 0, 0
    for index, width in enumerate(widths):
        a, b, c, d = points[index*3:index*3+4]
        if start >= white:
            assert (a, b, c, d) == (16383,)*4
        for sample in range(width):
            t = sample / width
            value = (1-t)**3*a + 3*(1-t)**2*t*b + 3*(1-t)*t*t*c + t**3*d
            assert previous - 1e-9 <= value <= 16383 + 1e-9
            previous = value
        start += width


@pytest.mark.parametrize('changes', [
    {'white': 0}, {'white': float('nan')}, {'white': 4096},
    {'strength': 0}, {'strength': float('inf')},
    {'widths': []}, {'widths': [4095]}, {'widths': [4097, -1]},
    {'widths': [4096.0]},
])
def test_invalid_geometry_and_parameters_refuse(changes):
    arguments = dict(widths=[4096], white=4095, strength=15)
    arguments.update(changes)
    with pytest.raises(ValueError, match='headroom curve'):
        curve.log_curve(**arguments)
