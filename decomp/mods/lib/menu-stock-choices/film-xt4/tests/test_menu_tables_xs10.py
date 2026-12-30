"""lib/menu-stock-choices/film-xt4 against the X-S10 3.11 image (../xs10-311/menu_tables.json,
../xs10-311/film.generated.c), as test_menu_tables.py checks the X-T4 2.12's.

- The FILM SIMULATION headers carry property 0x446 (UI_SETP_FILM_SIM in the body's
  menu_setting_names fact) and their ACROS and MONOCHROME children 0x447 and 0x448.
- The property's setting-code table (setp_conv_tables slot 0x446) gives every stock key and the
  stored film behind it: the picker's keys are exactly its film keys, and every stock key lies
  below lib/films/three-film-choice's FILM_BODY_FIRST, so the added and card keys collide with none.
- lib/films/three-film-choice's rows, which the X-S10 compiles, name each stock key of the picker
  and the Q list once, with the stored film the setting-code table gives it, but for the X-S10's
  extra first row: key 0x17, stored 0xff, which no HIDE FILMS row names.
- The label words the facts name vary per row in the image's records, as on the X-T3 (whose word
  map is verified); the X-T4's is marked unverified."""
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

FACTS = json.loads((LIB / 'xs10-311/menu_tables.json').read_text())
LOCATED = json.loads(stock_facts.firmware_file(firmware_registry.load('xs10-311'), 'facts.json').read_text())['facts']
SYMBOLS = {name: row['address'] for name, row in LOCATED['mod_symbols']['value']['symbols'].items()}
PROPERTY = int(FACTS['property'], 16)
NONE, END = 0x7ffffffe, 0xffff
RECORD = 0x30
# The X-S10 picker's first row: a stock key the X-T4 lacks, stored film 0xff in the setting-code table.
EXTRA_KEY, EXTRA_STORED = 0x17, 0xff
BODY = (MODS / 'lib/films/three-film-choice/include/film_body_xt4.h').read_text()
PROPERTY_H = (MODS / 'lib/films/three-film-choice/include/xs10-311/film_body_property.h').read_text()
FIRST = int(re.search(r'#define FILM_BODY_FIRST (0x[0-9a-f]+)u', BODY).group(1), 16)
ROWS_C = (MODS / 'lib/films/three-film-choice/rows.c').read_text()
# Stored films (MODE_FSIM) of the visibility rows' IDs
# (lib/films/names.c): the IDs are the X-T3's for the same films.
STORED = {0: 0, 3: 3, 1: 1, 13: 13, 12: 12, 11: 11, 15: 19, 14: 18, 16: 20, 20: 14, 21: 16, 22: 15, 23: 17,
          7: 7, 9: 9, 8: 8, 10: 10, 5: 5}


@pytest.fixture(scope='module')
def read():
    try:
        return curve_registry.firmware_reader('xs10-311')
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


def words(read, address, count):
    return struct.unpack(f'<{count}I', read(address, 4 * count))


def stock_rows(read, rows_at):
    rows = []
    while (key := words(read, rows_at + 8 * len(rows), 1)[0]) != NONE:
        rows.append((key, words(read, rows_at + 8 * len(rows) + 4, 1)[0]))
    return rows


def setting_codes(read):
    """{key: stored film} of the film keys in property 0x446's setting-code table, rows {first,
    code, stored, remote} indexed by key, separators all NONE, ending in an all-0xffff row. The X-T4's
    first word is the row's key; the X-S10's is key + 1 (0 in the last row), so the key here is the
    row's index, which is the X-T4's key too. The legacy keys 2, 4 and 6 (stored F1c, B_AND_W,
    CHROME) have no code and no menu row; key 0x17 (stored 0xff) has no code but a menu row."""
    table = words(read, SYMBOLS['setp_conv_tables'] + 4 * PROPERTY, 1)[0]
    codes, key = {}, 0
    while (row := words(read, table + 16 * key, 4))[0] != END:
        if row[0] != NONE and row[2] != NONE and (row[1] != NONE or key == EXTRA_KEY):
            codes[key] = row[2]
        key += 1
    return codes


def test_the_property_is_ui_setp_film_sim():
    names = LOCATED['menu_setting_names']['value']
    assert (names['UI_SETP_FILM_SIM'], names['UI_SETP_FILM_SIM_ACROS'], names['UI_SETP_FILM_SIM_MONO']) == \
        (PROPERTY, 0x447, 0x448)
    assert '#define FILM_BODY_PROPERTY 0x446u' in PROPERTY_H


def test_headers_carry_the_film_property_and_its_filter_children(read):
    for spec in FACTS['lists'].values():
        for header in spec['headers']:
            assert struct.unpack('<H', read(SYMBOLS[header] + 4, 2))[0] == PROPERTY, header
        for child in spec['children'].values():
            assert struct.unpack('<H', read(SYMBOLS[child['table']] + 4, 2))[0] == int(child['property'], 16)


def test_stock_keys_are_the_setting_codes_and_lie_below_the_added_keys(read):
    codes = setting_codes(read)
    groups = {int(k, 16) for spec in FACTS['lists'].values() for k in spec['children']}
    picker = [k for k, _ in stock_rows(read, SYMBOLS['recmenu_fsim_rows'])]
    quick = [k for k, _ in stock_rows(read, SYMBOLS['quickmenu_fsim_rows'])]
    filters = [k for spec in FACTS['lists'].values() for child in spec['children'].values()
               for k, _ in stock_rows(read, words(read, SYMBOLS[child['table']] + 0x14, 1)[0])]
    assert set(picker) - groups | set(filters) == set(quick) == set(codes)
    assert max(codes) < FIRST and max(groups) < FIRST
    assert {codes[0xf], codes[0x10], codes[0x11]} == {19, 18, 20}      # Classic Neg., ETERNA, Bleach Bypass


def test_the_hide_films_rows_name_every_stock_key_with_its_film(read):
    codes = setting_codes(read)
    rows = re.findall(r'\{ "([^"]+)", \{([^}]*)\}, \d+, \{([^}]*)\}, \d+(, 1)? \}', ROWS_C)
    stock = [(label, [int(v) for v in ids.split(',')], [int(v, 16) for v in keys.split(',')])
             for label, ids, keys, added in rows if not added]
    added = [keys for _, _, keys, flag in rows if flag]
    assert len(added) == 4 and all('ADDED' in keys for keys in added)
    picker = [k for k, _ in stock_rows(read, SYMBOLS['recmenu_fsim_rows'])]
    assert (picker[0], codes[picker[0]]) == (EXTRA_KEY, EXTRA_STORED)
    assert [keys[0] for _, _, keys in stock] == picker[1:]
    for label, ids, keys in stock:
        films = keys[1:] if len(keys) > 1 else keys       # a group's parent key, then its filters' keys
        assert [STORED[i] for i in ids] == [codes[k] for k in films], label


def test_the_label_words_vary_per_row_in_the_records(read):
    for spec in FACTS['lists'].values():
        records = SYMBOLS[spec['stem'] + '_resources']
        rows = stock_rows(read, SYMBOLS[spec['stem'] + '_rows'])
        own = [words(read, records + RECORD * n, 12) for n, (_, child) in enumerate(rows) if not child]
        for role, index in spec['words'].items():
            if index >= 0:
                values = [record[index] for record in own]
                assert all(values) and len(set(values)) == len(values), (spec['stem'], role)
        assert spec['word_map'] == 'unverified'


def test_a_binding_with_card_films_saves_them_by_file_number():
    """A card film's picker key is its place among the files on the card, so SETTINGS.JSN must not name it by that."""
    source = (LIB / 'xs10-311/film.generated.c').read_text()
    assert FACTS['choice_codec'] == 'film'
    assert '.encode_choice = FM_filmEncodeChoice, .decode_choice = FM_filmDecodeStillChoice' in source
