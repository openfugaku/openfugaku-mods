"""lib/menu-stock-choices/noise-xt3's X-T4 2.12 binding against the X-T4 2.12 image (../xp4/noise.c,
../include/xt4-212/noise_body.h; the library selects it for that body, lib.json xp4_targets).

- NOISE_BODY_PROPERTY is UI_SETP_NR in the body's menu_setting_names fact, and the bound headers
  carry it; each header's id is its index in the table array, and they point at the rows and
  0x30-byte records the located rows name.
- Every 0x3bd header is bound: the I.Q. page, its MY MENU copy and the Q list. The body has no
  custom-setting editor picker for NOISE REDUCTION (the X-T3's C_SAVE_PARAM_NR_TBL).
- The rows are keys 8..0 with no children, as noise.c restates them, and the property's
  setting-code table stores each key as itself, so key 0 (-4) is stored 0 as on the X-T3.
- The label words noise.c declares vary per row: I.Q. words 1 and 2 (text ids), Q word 4 (icons)."""
import json
from pathlib import Path
import re
import struct
import sys

import pytest

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
MODS = LIB.parents[2]
ROOT = MODS.parents[1]
from decomp.mods.lib.films.xt3 import curve_registry  # noqa: E402
from tools import firmware_registry, stock_facts

TARGET = json.loads((MODS / 'targets/xt4-212.json').read_text())
FACTS = json.loads(stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'facts.json').read_text())['facts']
SYMBOLS = {name: row['address'] for name, row in FACTS['mod_symbols']['value']['symbols'].items()}
LAYOUT = TARGET['menu_layout']
FIELD = {f['name']: int(f['offset']) for f in LAYOUT['table_header']['fields']}
ROW_END = int(LAYOUT['row_end'], 16)
ARRAY = int(LAYOUT['table_array'], 16)
TABLES = 1226       # the table array's headers (menu_layout evidence)
BODY = (LIB / 'include/xt4-212/noise_body.h').read_text()
PROPERTY = int(re.search(r'#define NOISE_BODY_PROPERTY (0x[0-9a-f]+)u', BODY).group(1), 16)
RECORD = 0x30
ICON = (0xff000000, 0xff000fff)
LISTS = {
    'recmenu_nr': (('recmenu_nr_table', 352), ('recmenu_nr_alt_table', 221)),
    'quickmenu_nr': (('quickmenu_nr_table', 127),),
}


@pytest.fixture(scope='module')
def read():
    try:
        return curve_registry.firmware_reader('xt4-212')
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


def words(read, address, count):
    return struct.unpack(f'<{count}I', read(address, 4 * count))


def property_of(read, header):
    return struct.unpack('<H', read(header + FIELD['property'], 2))[0]


def stock_rows(read, stem):
    rows, at = [], SYMBOLS[stem + '_rows']
    while (key := words(read, at, 1)[0]) != ROW_END:
        rows.append((key, words(read, at + 4, 1)[0]))
        at += 8
    return rows


def test_the_property_is_the_body_s_noise_reduction_setting():
    assert FACTS['menu_setting_names']['value']['UI_SETP_NR'] == PROPERTY == 0x3bd
    for stem, headers in LISTS.items():
        for symbol, _ in headers:
            assert SYMBOLS[symbol] == FACTS['mod_symbols']['value']['symbols'][symbol]['address']


def test_headers_name_the_image_tables(read):
    for stem, headers in LISTS.items():
        for symbol, ident in headers:
            at = SYMBOLS[symbol]
            assert words(read, at + FIELD['id'], 1)[0] == ident, symbol
            assert words(read, ARRAY + 4 * ident, 1)[0] == at, symbol
            assert property_of(read, at) == PROPERTY, symbol
            assert words(read, at + FIELD['rows'], 2) == (SYMBOLS[stem + '_rows'], SYMBOLS[stem + '_resources'])


def test_every_noise_reduction_table_is_bound(read):
    found = {ident for ident in range(TABLES) if property_of(read, words(read, ARRAY + 4 * ident, 1)[0]) == PROPERTY}
    assert found == {ident for headers in LISTS.values() for _, ident in headers}


def test_stock_rows_match_the_restated_rows(read):
    restated = re.search(r'#define LEVEL_ROWS \{(.*?)\{XPP_STOCK_ROW_END', (LIB / 'noise.c').read_text(), re.S).group(1)
    keys = [int(k) for k in re.findall(r'\{(\d+), 0\}', restated)]
    assert keys == list(range(8, -1, -1))
    for stem in LISTS:
        assert stock_rows(read, stem) == [(k, 0) for k in keys], stem


def test_each_key_is_stored_as_itself(read):
    table = words(read, SYMBOLS['setp_conv_tables'] + 4 * PROPERTY, 1)[0]
    rows = [struct.unpack('<4i', read(table + 16 * key, 16)) for key in range(10)]
    assert [(row[0], row[2]) for row in rows[:9]] == [(key, key) for key in range(9)]
    assert rows[9] == (0xffff,) * 4


def test_label_words_are_per_row_words(read):
    def records(stem):
        return [words(read, SYMBOLS[stem + '_resources'] + RECORD * n, 12) for n in range(9)]
    menu, quick = records('recmenu_nr'), records('quickmenu_nr')
    for word in (1, 2):
        values = [r[word] for r in menu]
        assert len(set(values)) == 9 and not any(ICON[0] <= v <= ICON[1] for v in values), word
    tiles = [r[4] for r in quick]
    assert len(set(tiles)) == 9 and all(ICON[0] <= v <= ICON[1] for v in tiles)
    assert len({r[0] for r in quick}) == 1 and len({r[3] for r in quick}) == 1
