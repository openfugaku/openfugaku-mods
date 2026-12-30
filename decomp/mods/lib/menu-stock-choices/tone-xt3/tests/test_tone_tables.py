"""lib/menu-stock-choices/tone-xt3 against the X-T3 5.11 image (../tone.c).

- The bound headers have HIGHLIGHT TONE's property 0x31e or SHADOW TONE's 0x320, each header's id
  is its index in the table array, and they point at the rows and 0x30-byte records the target
  names.
- Every 0x31e and 0x320 header is bound; the custom-setting editor's (ids 602 and 603, own rows and
  records) is a third list per setting.
- The rows are keys 0..6 with no children, as tone.c restates them, and the conversion table of each
  property gives those keys +4..-2 (tenths in column 3), the order tone-steps/xp4 relies on.
- The label words tone.c declares vary per row: I.Q. words 1 and 2 (text ids), Q word 4 (icons)."""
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
RECORD = 0x30
ICON = (0xff000000, 0xff000fff)
SETTINGS = {
    'highlight': (0x31e, {
        'recmenu_highlight': (('recmenu_highlight_table', 289), ('recmenu_highlight_alt_table', 180)),
        'quickmenu_highlight': (('quickmenu_highlight_table', 114),),
        'csave_highlight': (('csave_highlight_table', 602),),
    }, 602),
    'shadow': (0x320, {
        'recmenu_shadow': (('recmenu_shadow_table', 290), ('recmenu_shadow_alt_table', 181)),
        'quickmenu_shadow': (('quickmenu_shadow_table', 116),),
        'csave_shadow': (('csave_shadow_table', 603),),
    }, 603),
}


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


@pytest.mark.parametrize('axis', SETTINGS)
def test_headers_name_the_image_tables(read, axis):
    prop, lists, _ = SETTINGS[axis]
    for stem, headers in lists.items():
        for symbol, ident in headers:
            at = SYMBOLS[symbol]
            assert words(read, at + FIELD['id'], 1)[0] == ident, symbol
            assert words(read, ARRAY + 4 * ident, 1)[0] == at, symbol
            assert property_of(read, at) == prop, symbol
            assert words(read, at + FIELD['rows'], 2) == (SYMBOLS[stem + '_rows'], SYMBOLS[stem + '_resources'])


@pytest.mark.parametrize('axis', SETTINGS)
def test_every_table_of_the_setting_is_bound(read, axis):
    prop, lists, editor_id = SETTINGS[axis]
    found = {}
    for ident in range(964):
        at = words(read, ARRAY + 4 * ident, 1)[0]
        if property_of(read, at) == prop:
            found[ident] = at
    bound = {ident for headers in lists.values() for _, ident in headers}
    assert set(found) == bound
    editor_rows = words(read, found[editor_id] + FIELD['rows'], 1)[0]
    assert editor_rows not in (SYMBOLS[f'recmenu_{axis}_rows'], SYMBOLS[f'quickmenu_{axis}_rows'])


def test_stock_rows_match_the_restated_rows(read):
    restated = re.search(r'#define LEVEL_ROWS \{(.*?)\{XPP_STOCK_ROW_END', (LIB / 'tone.c').read_text(), re.S).group(1)
    keys = [int(k) for k in re.findall(r'\{(\d+), 0\}', restated)]
    assert keys == list(range(7))
    for _, lists, _ in SETTINGS.values():
        for stem in lists:
            assert stock_rows(read, stem) == [(k, 0) for k in keys], stem


@pytest.mark.parametrize('axis', SETTINGS)
def test_keys_are_plus_four_to_minus_two(read, axis):
    prop = SETTINGS[axis][0]
    table = words(read, SYMBOLS['setp_conv_tables'] + 4 * prop, 1)[0]
    tenths = []
    while (row := words(read, table + 16 * len(tenths), 4)) != (0xffff,) * 4:
        assert row[0] == row[2] == len(tenths), row
        tenths.append(row[3] - (1 << 32) if row[3] & 0x80000000 else row[3])
    assert tenths == [40, 30, 20, 10, 0, -10, -20]


@pytest.mark.parametrize('axis', SETTINGS)
def test_label_words_are_per_row_words(read, axis):
    def records(stem):
        return [words(read, SYMBOLS[stem + '_resources'] + RECORD * n, 12) for n in range(7)]
    menu, quick, csave = records(f'recmenu_{axis}'), records(f'quickmenu_{axis}'), records(f'csave_{axis}')
    for word in (1, 2):
        values = [r[word] for r in menu]
        assert len(set(values)) == 7 and not any(ICON[0] <= v <= ICON[1] for v in values), word
    tiles = [r[4] for r in quick]
    assert len(set(tiles)) == 7 and all(ICON[0] <= v <= ICON[1] for v in tiles)
    assert len({r[0] for r in quick}) == 1 and len({r[3] for r in quick}) == 1
    assert [r[1:3] for r in csave] == [r[1:3] for r in menu]
