"""lib/menu-stock-choices/film-xt4 against the X-T4 2.12 image (../menu_tables.json, ../film.generated.c).

- The FILM SIMULATION headers carry property 0x42e (UI_SETP_FILM_SIM in the body's
  menu_setting_names fact) and their ACROS and MONOCHROME children 0x42f and 0x430.
- The property's setting-code table (setp_conv_tables slot 0x42e) gives every stock key and the
  stored film behind it: the picker's keys are exactly its film keys, and every stock key lies
  below lib/films/three-film-choice's FILM_BODY_FIRST, so the added and card keys collide with none.
- lib/films/three-film-choice's rows name each stock key of the picker and the Q list once, with the
  stored film the setting-code table gives it.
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

FACTS = json.loads((LIB / 'menu_tables.json').read_text())
LOCATED = json.loads(stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'facts.json').read_text())['facts']
SYMBOLS = {name: row['address'] for name, row in LOCATED['mod_symbols']['value']['symbols'].items()}
PROPERTY = int(FACTS['property'], 16)
NONE, END = 0x7ffffffe, 0xffff
RECORD = 0x30
BODY = (MODS / 'lib/films/three-film-choice/include/film_body_xt4.h').read_text()
PROPERTY_H = (MODS / 'lib/films/three-film-choice/include/xt4-212/film_body_property.h').read_text()
FIRST = int(re.search(r'#define FILM_BODY_FIRST (0x[0-9a-f]+)u', BODY).group(1), 16)
ROWS_C = (MODS / 'lib/films/three-film-choice/rows.c').read_text()
# Stored films (MODE_FSIM) of the visibility rows' IDs
# (lib/films/names.c): the IDs are the X-T3's for the same films.
STORED = {0: 0, 3: 3, 1: 1, 13: 13, 12: 12, 11: 11, 15: 19, 14: 18, 16: 20, 20: 14, 21: 16, 22: 15, 23: 17,
          7: 7, 9: 9, 8: 8, 10: 10, 5: 5}


@pytest.fixture(scope='module')
def read():
    try:
        return curve_registry.firmware_reader('xt4-212')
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
    """{key: stored film} of the film keys in property 0x42e's setting-code table, rows {key, code,
    stored, remote}, separators all NONE, ending in an all-0xffff row. The legacy keys 2, 4 and 6
    (stored F1c, B_AND_W, CHROME) have no code and no menu row."""
    table = words(read, SYMBOLS['setp_conv_tables'] + 4 * PROPERTY, 1)[0]
    codes, at = {}, table
    while (row := words(read, at, 4))[0] != END:
        if NONE not in row[:3]:
            codes[row[0]] = row[2]
        at += 16
    return codes


def test_the_property_is_ui_setp_film_sim():
    names = LOCATED['menu_setting_names']['value']
    assert (names['UI_SETP_FILM_SIM'], names['UI_SETP_FILM_SIM_ACROS'], names['UI_SETP_FILM_SIM_MONO']) == \
        (PROPERTY, 0x42f, 0x430)
    assert '#define FILM_BODY_PROPERTY 0x42eu' in PROPERTY_H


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
    assert [keys[0] for _, _, keys in stock] == picker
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
