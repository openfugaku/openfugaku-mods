"""lib/menu's SCREEN SET-UP list on the X-T30 2.01: the declared list against the firmware image.

The target header (decomp/mods/targets/xt30-201.h) declares the stock rows the engine keeps in front of the rows it
adds. The firmware's own UI_MENU_TBLID_* names identify the table: X-T3 table IDs name other tables here."""
import json
from pathlib import Path
import re
import struct

import pytest

MODS = Path(__file__).resolve().parents[4]
FIRMWARE = 'xt30-201'
TARGET = json.loads((MODS / f'targets/{FIRMWARE}.json').read_text())
HEADER = (MODS / f'targets/{FIRMWARE}.h').read_text().replace('\\\n', ' ')
TABLE = int(TARGET['symbols']['setup_show_table'], 16)
SETUP = int(TARGET['symbols']['setup_table'], 16)
FIELD = {f['name']: int(f['offset']) for f in TARGET['menu_layout']['table_header']['fields']}
ROW_END = int(TARGET['menu_layout']['row_end'], 16)
LABEL_WORD = 2      # menu_entries.c reads a SCREEN SET-UP row's label from this word of its 12-word record


def define(name):
    values = [int(v, 0) for v in re.findall(r'(0x[0-9a-f]+|\d+)u', re.search(rf'^#define {name} (.*)$', HEADER, re.M)[1])]
    return values if name.endswith('_ROWS') and len(values) > 1 else values[0]


@pytest.fixture(scope='module')
def corpus():
    from tools.bringup.locators.corpus import Corpus
    try:
        return Corpus(FIRMWARE)
    except (OSError, ValueError) as error:      # firmware not materialized
        pytest.skip(str(error))


def words(corpus, address, count=1):
    return struct.unpack(f'<{count}I', corpus.read(address, 4 * count))


def rows(corpus, table):
    base, pairs = words(corpus, table + FIELD['rows'])[0], []
    while (pair := words(corpus, base + 8 * len(pairs), 2))[0] != ROW_END:
        pairs.append(pair)
    assert pair == (ROW_END, 0)
    return pairs


def test_the_firmware_names_the_table_screen_setup(corpus):
    from tools.bringup.locators.xp4_menu_tables import table_ids
    ids = table_ids(corpus)
    assert words(corpus, TABLE + FIELD['id'])[0] == ids['UI_MENU_TBLID_UIMENUCOM_SETUP_SHOW_TBL']
    assert TARGET['menu_layout']['list_heads']['screen'] == 'setup_show_table'
    assert words(corpus, TABLE + FIELD['parent'])[0] == SETUP
    assert (0x8a, TABLE) in rows(corpus, SETUP)


def test_the_declared_list_is_the_image_list(corpus):
    assert words(corpus, TABLE + FIELD['rows'])[0] == define('XPP_SCREEN_ROWS')
    assert words(corpus, TABLE + FIELD['resources'])[0] == define('XPP_SCREEN_RESOURCES')
    pairs = rows(corpus, TABLE)
    assert len(pairs) == define('XPP_SCREEN_STOCK_COUNT') == 20
    assert [word for pair in pairs for word in pair] == define('XPP_SCREEN_STOCK_ROWS')


def test_each_record_holds_its_label_in_word_2(corpus):
    for row in range(define('XPP_SCREEN_STOCK_COUNT')):
        record = words(corpus, define('XPP_SCREEN_RESOURCES') + 48 * row, 12)
        assert record[LABEL_WORD] and not any(record[1:LABEL_WORD] + record[LABEL_WORD + 1:]), row
