"""The X-S10 3.11 facts bracket.c, xs10-311/bracket_hooks.S and custom-settings-bkt/xpp/shooting_rows.c rely on.
No build and no firmware execution: the instructions and tables are read from the firmware.

- still_record_setup stores frame 1's bracket film in its request at the hooked word, on the drive 6 path, and
  still_record_clone stores frame [fp, #-0x28]'s at the other.
- Each field's request offset is the one the request builder fills from the shooting state's byte of that property,
  and stock reads that byte in the developer code (conversion column 2) or writes it from that column.
- The film is stored in another code than the developer reads (XPP_BKT_FILM_CONVERT).
- backup_get_by_profile passes AUTO UPDATE SETTING's state to the getter, which picks the copy of C1..C4."""
import json
import re
import struct
from pathlib import Path

import pytest

from tools.code_shape import digest

MODS = Path(__file__).resolve().parents[5]
FIRMWARE = 'xs10-311'
TARGET = json.loads((MODS / 'targets' / f'{FIRMWARE}.json').read_text())
SYMBOLS = {name: int(value, 16) for name, value in TARGET['symbols'].items()}
DEFINES = TARGET['defines']
HOOKS = (Path(__file__).resolve().parents[1] / FIRMWARE / 'bracket_hooks.S').read_text()
END = 0xffff
HOLE = 0x7ffffffe
FRAME = 0x28                        # still_record_clone keeps the frame number at [fp, #-0x28]
CONV_LOOKUP = 0x0102300c             # conv_lookup(property, value, from, to): 1 stored, 3 developer, 0 the row
GETTER = 0x011316f0                 # facts.json backup_get: the settings switch behind the four-argument entry
FILM_CASE = 0x01139fb8              # its case of property 0x446
SHOOTING_SETTING = 0x015566f8       # UIMENUCOM_RECMENU_REC_TBL

# property: (the shooting state's byte, signed, the builder's store into the request, where stock ties the property to
# the byte). 'read' is the call conv_lookup(property, byte, 3, 0), which looks the byte up in column 2; 'write' is the
# settings loader's call of the byte's setter with conv_lookup(property, stored, 1, 3), column 2 again.
FIELDS = {
    0x446: (0x79, False, 0x012c9614, ('read', 0x01182a88)),     # film
    0x45e: (0x7a, False, 0x012c961c, ('read', 0x01182aa0)),     # dynamic range
    0x46b: (0x7b, False, 0x012c95f4, ('read', 0x01182b20)),     # color
    0x46d: (0x73, False, 0x012c95ec, ('write', 0x0117ffe0)),    # sharpness
    0x3d3: (0x413, False, 0x012c965c, ('write', 0x01180670)),   # noise reduction
    0x471: (0x527, False, 0x012c9798, ('read', 0x01182d50)),    # highlight tone
    0x473: (0x528, False, 0x012c97a0, ('read', 0x01182d68)),    # shadow tone
    0xd3: (0x52d, False, 0x012c97a8, ('read', 0x0210a638)),     # grain effect
    0xd4: (0x52e, False, 0x012c97b0, ('read', 0x0210a65c)),     # grain size
    0xd6: (0x586, False, 0x012c9940, ('read', 0x0210a6e4)),     # color chrome effect
    0xd7: (0x587, False, 0x012c9948, ('read', 0x0210a708)),     # color chrome fx blue
    0x3d5: (0x5b5, True, 0x012c99e4, ('read', 0x0210a614)),     # clarity
    0x45a: (0x599, True, 0x012c99bc, ('write', 0x011770a4)),     # monochromatic color WC
    0x45c: (0x59a, True, 0x012c99c8, ('write', 0x01177118)),     # monochromatic color MG
}


def _define(name):
    return int(DEFINES[name], 16)


def _fields():
    return [(int(prop, 16), int(offset, 16)) for prop, offset in DEFINES['XPP_BKT_FIELDS']['x']]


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
    for index in range(64):
        row = struct.unpack('<4i', read(table + 16 * index, 16))
        if row[0] == END:
            return rows
        rows.append(row)
    raise AssertionError(f'{prop:#x}: no end row')


def _hook(symbol):
    match = re.search(rf'fm_hook_insn {symbol} \+ (0x[0-9a-f]+), \w+, (0x[0-9a-f]+)', HOOKS)
    return SYMBOLS[symbol] + int(match.group(1), 16), int(match.group(2), 16)


def _load(word):
    """(rt, offset) of `ldrb rt, [rn, #offset]`, else None."""
    return (word >> 12 & 15, word & 0xfff) if word & 0xfff00000 == 0xe5d00000 else None


def _immediates(read, start, end):
    """{register: value} of the mov / movw immediates in [start, end), the last one of each register."""
    values = {}
    for address in range(start, end, 4):
        word = _word(read, address)
        if word & 0xfff00000 == 0xe3000000:
            values[word >> 12 & 15] = (word >> 4 & 0xf000) | (word & 0xfff)
        elif word & 0xffff0000 == 0xe3a00000:
            rotate = (word >> 8 & 15) * 2
            value = word & 0xff
            values[word >> 12 & 15] = (value >> rotate | value << (32 - rotate)) & 0xffffffff if rotate else value
    return values


def _movw(register, value):
    return 0xe3000000 | (value & 0xf000) << 4 | register << 12 | (value & 0xfff)


def _branch(read, address):
    offset = _word(read, address) & 0xffffff
    return address + 8 + 4 * (offset - (1 << 24) if offset & 0x800000 else offset)


def test_frame_one_stores_its_bracket_film_on_the_drive_six_path(read):
    site, expected = _hook('still_record_setup')
    request, film = _define('XPP_BKT_RECORD_REQUEST'), _define('XPP_BKT_REQUEST_FILM')
    assert expected == 0xe5ca3000 | (request + film)                # strb r3, [sl, #0x5c4]
    assert _word(read, site) == expected
    assert _word(read, site - 4) == 0xe5da3000 | (request + 0x6c)   # ldrb r3, [sl, #0x614]
    assert _word(read, site - 0x10) == 0xe5da3000 | (request + _define('XPP_BKT_REQUEST_DRIVE'))
    assert _word(read, site - 0xc) == 0xe3530000 | _define('XPP_BKT_FILM_DRIVE')   # cmp r3, #6
    assert _word(read, site - 8) >> 24 == 0x1a                      # bne: other drives skip the store


def test_the_current_film_is_read_as_stocks_refresh_reads_it(read):
    """0x01180040 sets the UI's film from property 0x446 (0x01180198) except in the modes it tests first, which read
    0x44a (mode 0x2d: 0x449). XPP_BKT_OTHER_FILM_MODES are those modes."""
    code = [_word(read, 0x01180064 + 4 * index) for index in range(20)]
    assert digest(code) == '74e5dd9e972d9ccfe0b8e1773fc2e6d905be1b2856cfb7ebbdae2167a8e13c57'
    assert _branch(read, 0x011800b0) == 0x01180198
    assert _word(read, 0x0118019c) == 0xe3000446 and _branch(read, 0x011801a0) == 0x010210d0   # setp_get(0x446, 0)
    modes = {mode for first, last in DEFINES['XPP_BKT_OTHER_FILM_MODES']['x']
             for mode in range(int(first, 16), int(last, 16) + 1)}
    assert modes == {mode for mode in range(256) if mode in (1, 0x2d) or (mode - 5) & 0xff <= 1
                     or (mode - 8) & 0xff <= 5 or (mode - 0x10) & 0xff <= 0xc}


def test_frames_two_and_three_store_theirs_in_the_clone(read):
    site, expected = _hook('still_record_clone')
    request, film = _define('XPP_BKT_RECORD_REQUEST'), _define('XPP_BKT_REQUEST_FILM')
    assert expected == 0xe5c43000 | (request + film)                # strb r3, [r4, #0x5c4]
    assert _word(read, site) == expected
    assert _word(read, site - 4) == 0xe5d33000 | (request + 0x6c - 1)   # ldrb r3, [r3, #0x613]
    assert _word(read, site - 8) == 0xe0843003                      # add r3, r4, r3
    assert _word(read, site - 12) == 0xe51b3000 | FRAME             # ldr r3, [fp, #-0x28]: the frame
    assert f'ldr r1, [fp, #-{FRAME:#x}]' in HOOKS
    assert _word(read, 0x0227cf88) == 0xe50b3000 | FRAME            # the record's u16 +0x311c, stored there
    assert _word(read, site + 4) >> 24 == 0xea                      # b: the case ends after the store
    assert _word(read, 0x0227d2a4) == 0xe5d43000 | (request + _define('XPP_BKT_REQUEST_DRIVE'))
    assert _word(read, 0x0227d2b0) == 0xe3530000 | _define('XPP_BKT_FILM_DRIVE')
    assert _word(read, 0x0227d2b4) >> 24 == 0x0a and _branch(read, 0x0227d2b4) == site - 12


def test_each_thunk_resumes_after_its_store():
    for symbol, site, resume in (('still_record_setup', 0x170, 0x174), ('still_record_clone', 0x70c, 0x710)):
        assert f'fm_hook_insn {symbol} + {site:#x},' in HOOKS
        assert f'b {symbol} + {resume:#x}\n' in HOOKS


def test_the_declared_fields_are_the_checked_ones():
    declared = dict(_fields())
    declared[_define('XPP_BKT_FILM_PROPERTY')] = _define('XPP_BKT_REQUEST_FILM')
    declared[_define('XPP_BKT_DRANGE_PROPERTY')] = _define('XPP_BKT_DRANGE_OFFSET')
    assert declared.keys() == FIELDS.keys()
    assert len(set(declared.values())) == len(declared)


def test_the_builder_copies_each_fields_byte_to_the_declared_offset(read):
    declared = dict(_fields())
    declared[_define('XPP_BKT_FILM_PROPERTY')] = _define('XPP_BKT_REQUEST_FILM')
    declared[_define('XPP_BKT_DRANGE_PROPERTY')] = _define('XPP_BKT_DRANGE_OFFSET')
    for prop, (state, signed, store, _) in FIELDS.items():
        word = _word(read, store)
        assert word & 0xfff00000 == 0xe5c00000, hex(prop)           # strb
        assert word & 0xfff == declared[prop], hex(prop)
        if signed:                                                  # movw r3, #state; ldrsb r3, [r5, r3]
            assert (_word(read, store - 8), _word(read, store - 4)) == (_movw(3, state), 0xe19530d3), hex(prop)
        else:                                                       # ldrb rt, [rn, #state]
            assert _load(_word(read, store - 4)) == (word >> 12 & 15, state), hex(prop)


def test_stock_ties_each_state_byte_to_its_property_in_the_developer_code(read):
    for prop, (state, signed, _, (kind, site)) in FIELDS.items():
        if kind == 'read':
            assert _branch(read, site) == CONV_LOOKUP, hex(prop)
            values = _immediates(read, site - 0x14, site)
            assert (values[0], values[2], values[3]) == (prop, 3, 0), hex(prop)
            if signed:                                              # movw r0, #state; ldrsb r1, [r1, r0]
                assert _word(read, site - 12) & 0xfff0ffff == _movw(0, state) & 0xfff0ffff
                assert _word(read, site - 8) == 0xe19110d0, hex(prop)
            else:                                                   # ldrb r1, [rn, #state]
                assert _load(_word(read, site - 8)) == (1, state), hex(prop)
            continue
        calls = [address for address in range(site - 0x80, site, 4)
                 if _word(read, address) >> 24 == 0xeb and _branch(read, address) == CONV_LOOKUP]
        values = _immediates(read, calls[-1] - 0x10, calls[-1])
        assert (values[0], values[2], values[3]) == (prop, 1, 3), hex(prop)
        assert _word(read, calls[-1] + 4) == 0xe1a04000, hex(prop)  # mov r4, r0
        assert _word(read, site - 4) == (0xe6af0074 if signed else 0xe6ef0074), hex(prop)   # sxtb / uxtb r0, r4
        setter = _branch(read, site)
        assert 0xe5c34000 | state in [_word(read, setter + 4 * index) for index in range(32)], hex(prop)


def test_the_stored_film_is_not_the_developers(read):
    """Every film's stored code converts to one developer code, and they differ (PROVIA is stored 1, developed 0), so
    the hook must convert: XPP_BKT_FILM_CONVERT, no XPP_BKT_FILM_LAST."""
    assert _define('XPP_BKT_FILM_CONVERT') == 1 and 'XPP_BKT_FILM_LAST' not in DEFINES
    films = {row[0]: row[2] for row in _rows(read, _define('XPP_BKT_FILM_PROPERTY')) if HOLE not in (row[0], row[2])}
    assert {code: films[code] for code in (1, 2, 4)} == {1: 0, 2: 1, 4: 3}      # PROVIA, ASTIA, Velvia
    assert len(set(films.values())) == len(films)
    assert films[0] == 0xff                                         # AUTO: bracket.c keeps the shot's film


def test_each_field_converts_and_dr_codes_are_dr100_to_dr400(read):
    for prop, _ in _fields():
        assert _rows(read, prop), hex(prop)
    rows = {row[2]: row[3] for row in _rows(read, _define('XPP_BKT_DRANGE_PROPERTY'))}
    assert [rows[code] for code in (1, 2, 3)] == [100, 200, 400]


def test_backup_get_by_profile_passes_the_auto_update_state_to_the_getter(read):
    """0x010210f0(property, bank, kind, profile) stores the byte 0x01c1fbc4 as the getter's fifth argument."""
    assert _define('XPP_BACKUP_GET_COPY_ARGUMENT') == 1
    entry = SYMBOLS['backup_get_by_profile']
    words = [_word(read, entry + 4 * index) for index in range(9)]
    assert words[:3] == [0xe92d4800, 0xe28db004, 0xe24dd008]        # push {fp, lr}; add fp, sp, #4; sub sp, sp, #8
    load = next(index for index, word in enumerate(words) if word & 0xfffff000 == 0xe59fc000)
    base = _word(read, entry + 4 * load + 8 + (words[load] & 0xfff))
    assert base + (words[load + 1] & 0xfff) == 0x01c1fbc4 and words[load + 1] & 0xfffff000 == 0xe5dcc000
    assert words[load + 2] == 0xe58dc000                            # str ip, [sp]
    assert _branch(read, entry + 4 * (load + 3)) == GETTER
    # The getter keeps that argument in r1 and its film case picks the copy with it: at 1 profile * 0x400 + 0x7c45,
    # else profile * 0x1fc + 0x8e71.
    assert _word(read, GETTER + 0x10) == 0xe5db1004                 # ldrb r1, [fp, #4]
    assert _word(read, 0x01131718 + 4 * (_define('XPP_BKT_FILM_PROPERTY') - 1)) == FILM_CASE
    film = [_word(read, FILM_CASE + 4 * index) for index in range(18)]
    assert film[4] == 0xe3510001                                    # cmp r1, #1
    assert film[9] == 0x00813503 and film[11] == _movw(2, 0x7c45) & 0x0fffffff      # addeq r3, r1, r3, lsl #10
    assert film[12] == 0x13a00f7f and film[15] == _movw(2, 0x8e71) & 0x0fffffff | 0x10000000    # movne r0, #0x1fc


def test_the_shooting_setting_list_has_the_film_simulation_bkt_row(read):
    rows = _word(read, SHOOTING_SETTING + 0x14)
    keys = []
    for index in range(32):
        key, child = struct.unpack('<2I', read(rows + 8 * index, 8))
        if key == HOLE:
            break
        keys.append((key, child))
    assert len(keys) == 18
    assert keys[10] == (_define('XPP_BKT_FILM_ROW_KEY'), 0x0153bee8)
    assert struct.unpack('<H', read(0x0153bee8 + 4, 2))[0] == 0x44f
