"""lib/menu's SCREEN SET-UP list on the X-T4 2.12: the declared list against the firmware image.

menu_entries.c takes the stock list from the target's defines (decomp/mods/targets/xt4-212.json): XPP_SCREEN_ROWS and
XPP_SCREEN_RESOURCES are the words the table's hooks expect to replace, XPP_SCREEN_STOCK_ROWS the {key, child} pairs
it keeps in front of the rows the engine adds. The checks read the image through the firmware registry and fail if the
declaration or the firmware drifts."""
import json
from pathlib import Path
import struct

import pytest

HERE = Path(__file__).resolve().parent
MODS = HERE.parents[3]
from decomp.mods.lib.films.xt3 import curve_registry  # noqa: E402
from tools import firmware_registry, stock_facts

FIRMWARE = 'xt4-212'
TARGET = json.loads((MODS / f'targets/{FIRMWARE}.json').read_text())
DEFINES = TARGET['defines']
FACTS = json.loads(stock_facts.firmware_file(firmware_registry.load(FIRMWARE), 'facts.json').read_text())['facts']
TABLE = FACTS['mod_symbols']['value']['symbols']['setup_show_table']['address']
FIELD = {f['name']: int(f['offset']) for f in TARGET['menu_layout']['table_header']['fields']}
ROW_END = int(TARGET['menu_layout']['row_end'], 16)
SCREEN_KEY = 0x98    # SET UP's row that opens SCREEN SET-UP


def number(value):
    return int(value, 16)


@pytest.fixture(scope='module')
def read():
    try:
        return curve_registry.firmware_reader(FIRMWARE)
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


def word(read, address):
    return struct.unpack('<I', read(address, 4))[0]


def test_the_table_is_screen_setup_under_setup(read):
    assert TARGET['menu_layout']['list_heads']['screen'] == 'setup_show_table'
    assert word(read, TABLE + FIELD['id']) == 0x192
    parent = word(read, TABLE + FIELD['parent'])
    rows = word(read, parent + FIELD['rows'])
    pairs = []
    while (key := word(read, rows + 8 * len(pairs))) != ROW_END:
        pairs.append((key, word(read, rows + 8 * len(pairs) + 4)))
    assert (SCREEN_KEY, TABLE) in pairs


def test_the_rows_and_resources_words_are_the_declared_addresses(read):
    assert word(read, TABLE + FIELD['rows']) == number(DEFINES['XPP_SCREEN_ROWS'])
    assert word(read, TABLE + FIELD['resources']) == number(DEFINES['XPP_SCREEN_RESOURCES'])


def test_the_declared_stock_rows_are_the_image_rows_and_end_with_the_row_end(read):
    declared = [number(v) for v in DEFINES['XPP_SCREEN_STOCK_ROWS']]
    count = number(DEFINES['XPP_SCREEN_STOCK_COUNT'])
    base = number(DEFINES['XPP_SCREEN_ROWS'])
    assert count == 24 and len(declared) == 2 * count
    pairs = struct.unpack('<%dI' % (2 * count + 2), read(base, 8 * (count + 1)))
    assert list(pairs[:2 * count]) == declared
    assert pairs[2 * count:] == (ROW_END, 0)
