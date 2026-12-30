"""lib/menu-buttons on the X-T4 2.12: the declared BUTTON/DIAL SETTING list against the firmware image.

xp4/buttons.c takes the stock list from the target's defines (decomp/mods/targets/xt4-212.json, declared in
tools/bringup/mod_target.py): XPP_BUTTONS_ROWS and XPP_BUTTONS_RESOURCES are the words the table's hooks expect to replace,
XPP_BUTTONS_STOCK_ROWS the {key, child} pairs it keeps in front of the rows the engine adds. This check reads the image
through the firmware registry and fails if the declaration or the firmware drifts."""
import json
from pathlib import Path
import re
import struct
import sys

import pytest

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
MODS = LIB.parents[1]
ROOT = MODS.parents[1]
from decomp.mods.lib.films.xt3 import curve_registry  # noqa: E402
from tools import firmware_registry, stock_facts

TARGET = json.loads((MODS / 'targets/xt4-212.json').read_text())
DEFINES = TARGET['defines']
FACTS = json.loads(stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'facts.json').read_text())['facts']
TABLE = FACTS['mod_symbols']['value']['symbols']['setup_button_table']['address']
FIELD = {f['name']: int(f['offset']) for f in TARGET['menu_layout']['table_header']['fields']}
ROW_END = int(TARGET['menu_layout']['row_end'], 16)
HEADER = (LIB / 'xp4/include/x70_menu_buttons.h').read_text()
FIRST_KEY = int(re.search(r'X70_BUTTON_MENU_FIRST_KEY = (0x[0-9a-f]+)', HEADER).group(1), 16)


def number(value):
    return int(value, 16)


@pytest.fixture(scope='module')
def read():
    try:
        return curve_registry.firmware_reader('xt4-212')
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


def word(read, address):
    return struct.unpack('<I', read(address, 4))[0]


def test_the_rows_and_resources_words_are_the_declared_addresses(read):
    assert word(read, TABLE + FIELD['rows']) == number(DEFINES['XPP_BUTTONS_ROWS'])
    assert word(read, TABLE + FIELD['resources']) == number(DEFINES['XPP_BUTTONS_RESOURCES'])


def test_the_declared_stock_rows_are_the_image_rows_and_end_with_the_row_end(read):
    declared = [number(v) for v in DEFINES['XPP_BUTTONS_STOCK_ROWS']]
    count = number(DEFINES['XPP_BUTTONS_STOCK_COUNT'])
    base = number(DEFINES['XPP_BUTTONS_ROWS'])
    assert count == 19 and len(declared) == 2 * count
    pairs = struct.unpack('<%dI' % (2 * count + 2), read(base, 8 * (count + 1)))
    assert list(pairs[:2 * count]) == declared
    assert pairs[2 * count:] == (ROW_END, 0)


def test_every_stock_key_is_below_the_first_engine_key():
    keys = [number(v) for v in DEFINES['XPP_BUTTONS_STOCK_ROWS']][::2]
    assert FIRST_KEY == 0x1f0
    assert max(keys) < FIRST_KEY, [hex(k) for k in keys]
    assert len(set(keys)) == len(keys)
