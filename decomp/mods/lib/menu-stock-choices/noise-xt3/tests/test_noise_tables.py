"""lib/menu-stock-choices/noise-xt3 against the X-T3 5.11 image (../noise.c).

- The bound headers have NOISE REDUCTION's property 0x292 (include/noise_body.h), each header's id is its index in the
  table array, and they point at the rows and 0x30-byte records the target names.
- Every 0x292 header is bound; the custom-setting editor's (id 606, own rows and records) is a third list.
- The rows are keys 8..0 with no children, as noise.c restates them.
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
from decomp.mods.lib.films.xt3 import curve_registry  # noqa: E402

TARGET = json.loads((MODS / 'targets/xt3-511.json').read_text())
SYMBOLS = {name: int(value, 16) for name, value in TARGET['symbols'].items()}
LAYOUT = TARGET['menu_layout']
FIELD = {f['name']: int(f['offset']) for f in LAYOUT['table_header']['fields']}
ROW_END = int(LAYOUT['row_end'], 16)
ARRAY = int(LAYOUT['table_array'], 16)
PROPERTY = int(re.search(r'#define NOISE_BODY_PROPERTY (0x[0-9a-f]+)u', (LIB / 'include/noise_body.h').read_text()).group(1), 16)
RECORD = 0x30
ICON = (0xff000000, 0xff000fff)
LISTS = {
    'recmenu_nr': (('recmenu_nr_table', 293), ('recmenu_nr_alt_table', 184)),
    'quickmenu_nr': (('quickmenu_nr_table', 104),),
    'csave_nr': (('csave_nr_table', 606),),
}
CUSTOM_EDITOR = 606


@pytest.fixture(scope='module')
def read():
    try:
        return curve_registry.firmware_reader('xt3-511')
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


def test_headers_name_the_image_tables(read):
    for stem, headers in LISTS.items():
        for symbol, ident in headers:
            at = SYMBOLS[symbol]
            assert words(read, at + FIELD['id'], 1)[0] == ident, symbol
            assert words(read, ARRAY + 4 * ident, 1)[0] == at, symbol
            assert property_of(read, at) == PROPERTY, symbol
            assert words(read, at + FIELD['rows'], 2) == (SYMBOLS[stem + '_rows'], SYMBOLS[stem + '_resources'])


def test_every_noise_reduction_table_is_bound(read):
    found = {}
    for ident in range(964):
        at = words(read, ARRAY + 4 * ident, 1)[0]
        if property_of(read, at) == PROPERTY:
            found[ident] = at
    bound = {ident for headers in LISTS.values() for _, ident in headers}
    assert set(found) == bound
    assert CUSTOM_EDITOR in bound
    editor = found[CUSTOM_EDITOR]
    assert words(read, editor + FIELD['rows'], 1)[0] not in (SYMBOLS['recmenu_nr_rows'], SYMBOLS['quickmenu_nr_rows'])


def test_stock_rows_match_the_restated_rows(read):
    restated = re.search(r'#define LEVEL_ROWS \{(.*?)\{XPP_STOCK_ROW_END', (LIB / 'noise.c').read_text(), re.S).group(1)
    keys = [int(k) for k in re.findall(r'\{(\d+), 0\}', restated)]
    assert keys == list(range(8, -1, -1))
    for stem in LISTS:
        assert stock_rows(read, stem) == [(k, 0) for k in keys], stem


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


def test_the_custom_editor_records_carry_the_i_q_label_words(read):
    def records(stem):
        return [words(read, SYMBOLS[stem + '_resources'] + RECORD * n, 12) for n in range(9)]
    assert [r[1:3] for r in records('csave_nr')] == [r[1:3] for r in records('recmenu_nr')]
