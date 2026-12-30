"""History arithmetic and admission; no firmware or camera inputs."""
import ctypes
from pathlib import Path
import random
import subprocess

import pytest

ROW = ctypes.c_short * 256
ROWS = ROW * 64
VALID = ctypes.c_ubyte * 64


class History(ctypes.Structure):
    _fields_ = [('rows', ctypes.POINTER(ROW)), ('valid', ctypes.POINTER(ctypes.c_ubyte)),
                ('cursor', ctypes.c_uint), ('count', ctypes.c_uint),
                ('current_weight', ctypes.c_short), ('shift', ctypes.c_int)]


@pytest.fixture(scope='module')
def average(tmp_path_factory):
    root = Path(__file__).resolve().parents[1]
    output = tmp_path_factory.mktemp('metering-history') / 'average.so'
    subprocess.run(['cc', '-shared', '-fPIC', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-I' + str(root / 'include'), str(root / 'average.c'),
                    '-o', str(output)], check=True)
    library = ctypes.CDLL(str(output))
    library.FM_metering_history_average.argtypes = (ctypes.POINTER(History),
                                                    ctypes.POINTER(ctypes.c_short))
    return library.FM_metering_history_average


def halfword(value):
    return (value + 32768) % 65536 - 32768


def trunc_div(numerator, denominator):
    return (1 if numerator >= 0 else -1) * (abs(numerator) // denominator)


def test_ring_wrap_counts_current_row_twice(average):
    rows = ROWS()
    rows[0][:] = [100] * 256
    rows[63][:] = [500] * 256
    output = ROW()
    history = History(rows, VALID(*([1] * 64)), 0, 2, 2, 7)
    assert average(history, output) == 1
    assert list(output) == [207] * 256  # (2*100 + 100 + 500)/4 + 7


@pytest.mark.parametrize('cursor,count,weight,missing', [
    (64, 1, 1, None), (0, 65, 1, None), (0, 0xffffffff, 1, None),
    (0, 0, 0, None), (0, 2, -2, None), (0, 2, -3, None),
    (0, 0, 1, 0), (0, 2, 2, 63), (2, 3, 2, 0),
])
def test_unavailable_history_never_publishes_partial_output(average, cursor, count, weight, missing):
    rows, valid, output = ROWS(), VALID(*([1] * 64)), ROW(*([1234] * 256))
    if missing is not None:
        valid[missing] = 0
    history = History(rows, valid, cursor, count, weight, 0)
    assert average(history, output) == 0
    assert list(output) == [1234] * 256


def test_null_inputs_decline(average):
    rows, valid, output = ROWS(), VALID(*([1] * 64)), ROW()
    assert average(None, output) == 0
    assert average(History(None, valid, 0, 1, 1, 0), output) == 0
    assert average(History(rows, None, 0, 1, 1, 0), output) == 0
    assert average(History(rows, valid, 0, 1, 1, 0), None) == 0


def test_signed_weights_division_and_report_shift_match_independent_model(average):
    rng = random.Random(0x58505048)
    rows = ROWS(*(ROW(*(rng.randint(-32768, 32767) for _ in range(256))) for _ in range(64)))
    valid, output = VALID(*([1] * 64)), ROW()
    for _ in range(100):
        count, cursor = rng.randint(0, 64), rng.randrange(64)
        weight = rng.randint(max(-count + 1, -32768), 32767)
        shift = rng.choice([-2147483648, -65535, -100, 0, 700, 65535, 2147483647])
        history = History(rows, valid, cursor, count, weight, shift)
        assert average(history, output) == 1
        expected = [halfword(trunc_div(weight * rows[cursor][cell] +
                     sum(rows[(cursor - i) % 64][cell] for i in range(count)),
                     weight + count) + shift) for cell in range(256)]
        assert list(output) == expected
