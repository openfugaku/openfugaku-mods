"""The X-T3 5.11 facts bracket.c and xt3-511/bracket_hooks.S rely on. No build and no firmware
execution: the instructions and tables are read from the firmware.

- still_record_setup stores frame 1's bracket film in its request at the hooked word, on the
  drive 6 path, and still_record_clone stores frame (sb - r5)'s at the other.
- Every FILM BKT picker key is a film the hook may write as stored: at most XPP_BKT_FILM_LAST,
  and property 0x2fc's conversion rows map each code they hold to itself.
- Each field converts through a conversion table, and the DR codes 1..3 are DR100..DR400."""
import json
import re
import struct
from pathlib import Path

import pytest

MODS = Path(__file__).resolve().parents[5]
FIRMWARE = 'xt3-511'
TARGET = json.loads((MODS / 'targets' / f'{FIRMWARE}.json').read_text())
SYMBOLS = {name: int(value, 16) for name, value in TARGET['symbols'].items()}
HEADER = (MODS / 'targets' / f'{FIRMWARE}.h').read_text()
HOOKS = (Path(__file__).resolve().parents[1] / FIRMWARE / 'bracket_hooks.S').read_text()
END = 0xffff
HOLE = 0x7ffffffe


def _define(name):
    value = re.search(rf'^#define {name} (0x[0-9a-f]+|\d+)u?$', HEADER, re.M)
    assert value, name
    return int(value.group(1), 0)


def _fields():
    body = re.search(r'#define XPP_BKT_FIELDS\(X\) \\\n((?:.*\\\n)*.*\n)', HEADER).group(1)
    named = {'XPP_SETP_HIGHLIGHT': _define('XPP_SETP_HIGHLIGHT'), 'XPP_SETP_SHADOW': _define('XPP_SETP_SHADOW'),
             'XPP_SETP_GRAIN': _define('XPP_SETP_GRAIN')}
    return [(named.get(p) or int(p.rstrip('u'), 0), int(o.rstrip('u'), 0))
            for p, o in re.findall(r'X\(([^,]+), ([^)]+)\)', body)]


@pytest.fixture(scope='module')
def read():
    from decomp.mods.lib.films.xt3 import curve_registry
    try:
        reader = curve_registry.firmware_reader(FIRMWARE)
        reader(SYMBOLS['still_record_setup'], 4)
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))
    return reader


def _word(read, address):
    return struct.unpack('<I', read(address, 4))[0]


def _rows(read, prop):
    table = _word(read, SYMBOLS['setp_conv_tables'] + 4 * prop)
    rows = []
    for index in range(48):
        row = struct.unpack('<4I', read(table + 16 * index, 16))
        if row[0] == END:
            return rows
        rows.append(row)
    raise AssertionError(f'{prop:#x}: no end row')


def _hook(symbol):
    match = re.search(rf'fm_hook_insn {symbol} \+ (0x[0-9a-f]+), \w+, (0x[0-9a-f]+)', HOOKS)
    return SYMBOLS[symbol] + int(match.group(1), 16), int(match.group(2), 16)


def test_frame_one_stores_its_bracket_film_on_the_drive_six_path(read):
    site, expected = _hook('still_record_setup')
    request, film = _define('XPP_BKT_RECORD_REQUEST'), _define('XPP_BKT_REQUEST_FILM')
    assert expected == 0xe5ca3000 | (request + film)            # strb r3, [sl, #0x384]
    assert _word(read, site) == expected
    assert _word(read, site - 4) == 0xe5da3000 | (request + 0x70)   # ldrb r3, [sl, #0x3d8]
    assert _word(read, site - 0x10) == 0xe5da3000 | (request + _define('XPP_BKT_REQUEST_DRIVE'))
    assert _word(read, site - 0xc) == 0xe3530000 | _define('XPP_BKT_FILM_DRIVE')   # cmp r3, #6
    assert _word(read, site - 8) >> 24 == 0x1a                  # bne: other drives skip the store


def test_frames_two_and_three_store_theirs_in_the_clone(read):
    site, expected = _hook('still_record_clone')
    request, film = _define('XPP_BKT_RECORD_REQUEST'), _define('XPP_BKT_REQUEST_FILM')
    assert expected == 0xe5c53000 | (request + film)            # strb r3, [r5, #0x384]
    assert _word(read, site) == expected
    assert _word(read, site - 4) == 0xe5d93000 | (request + 0x70 - 1)   # ldrb r3, [sb, #0x3d7]
    assert _word(read, site - 8) == 0xe0859009                  # add sb, r5, sb: sb - r5 is the frame
    assert _word(read, site + 4) >> 24 == 0xea                  # b: the case ends after the store


def test_every_picker_film_is_written_as_stored(read):
    last = _define('XPP_BKT_FILM_LAST')
    keys = []
    for index in range(32):
        key, _ = struct.unpack('<2I', read(SYMBOLS['bkt_fsim1_rows'] + 8 * index, 8))
        if key == HOLE:
            break
        keys.append(key)
    assert keys and max(keys) == last
    for row in _rows(read, _define('XPP_BKT_FILM_PROPERTY')):
        assert row[0] in (HOLE, row[2]), row


def test_each_field_converts_and_dr_codes_are_dr100_to_dr400(read):
    for prop, _ in _fields():
        assert _rows(read, prop), hex(prop)
    rows = {row[2]: row[3] for row in _rows(read, _define('XPP_BKT_DRANGE_PROPERTY'))}
    assert [rows[code] for code in (1, 2, 3)] == [100, 200, 400]
