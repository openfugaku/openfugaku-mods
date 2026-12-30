"""lib/menu-stock-choices/tone-xt3/xpro3-200-xp4/tone.c against the X-Pro3 2.00 image: the TONE CURVE graph's
HIGHLIGHT and SHADOW headers (tables 458 and 459, kind 4) point at the rows and records the target names, the rows
are keys 0..6 with no children (tone.c restates them), word 2 of each record is the row's text, and curve_order
lays the stock keys and tone-steps' keys 10..15 out in value order (+4, +3.5, +3 .. -1.5, -2)."""
import json
from pathlib import Path
import re
import struct

import pytest

from decomp.mods.lib.films.xt3 import curve_registry

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
MODS = LIB.parents[2]

SYMBOLS = {name: int(value, 16) for name, value in
           json.loads((MODS / 'targets/xpro3-200-xp4.json').read_text())['symbols'].items()}
ROW_END = 0x7ffffffe
HEADER = struct.Struct('<HBBHHIIIIII')     # idx, kind, flags, property, res, rpp, zero, parent, rows, records, id
AXES = {'highlight': (0x3fc, 458, 0x623), 'shadow': (0x3fe, 459, 0x631)}
# tone-steps' keys 10..15 in half units, and the stock keys 0..6 (+4..-2).
HALVES = {10: 7, 11: 5, 12: 3, 13: 1, 14: -1, 15: -3}


@pytest.fixture(scope='module')
def read():
    try:
        return curve_registry.firmware_reader('xpro3-200')
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


@pytest.mark.parametrize('axis', AXES)
def test_curve_headers_name_the_image_tables(read, axis):
    prop, ident, text = AXES[axis]
    header = HEADER.unpack(read(SYMBOLS[f'recmenu_{axis}_table'], HEADER.size))
    assert (header[1], header[3], header[10]) == (4, prop, ident)
    assert header[8:10] == (SYMBOLS[f'recmenu_{axis}_rows'], SYMBOLS[f'recmenu_{axis}_resources'])
    rows = struct.unpack('<16I', read(header[8], 64))
    assert rows[:16] == tuple(v for k in range(7) for v in (k, 0)) + (ROW_END, 0)
    for k in range(7):
        assert struct.unpack('<I', read(header[9] + 0x30 * k + 8, 4))[0] == text + k


def test_curve_order_is_value_order():
    source = (LIB / 'xpro3-200-xp4/tone.c').read_text()
    order = [int(v) for v in re.search(r'curve_order\[[^]]*\] = \{([^}]*)\}', source).group(1).split(',')]
    keys = [index if index < 7 else 10 + index - 7 for index in order]
    halves = [2 * (4 - key) if key < 7 else HALVES[key] for key in keys]
    assert sorted(order) == list(range(13))
    assert halves == list(range(8, -5, -1))
