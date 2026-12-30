"""lib/menu-stock-choices/film-xt4 against the X-E4 2.01 image (../xe4-201/menu_tables.json).

The lists hold the X-T4's keys and stored films under the X-E4's own property numbers. The first word
of an X-E4 setting-code row is key + 1, so the codes are indexed by row."""
import json
import re

import pytest

from decomp.mods.lib.menu_stock_choices.film_xt4.tests import test_menu_tables as xt4
from tools import firmware_registry, stock_facts

FACTS = json.loads((xt4.LIB / 'xe4-201/menu_tables.json').read_text())
SYMBOLS = {name: int(value, 16) for name, value in
           json.loads((xt4.ROOT / 'decomp/mods/targets/xe4-201.json').read_text())['symbols'].items()}
NAMES = json.loads(stock_facts.firmware_file(firmware_registry.load('xe4-201'), 'facts.json').read_text())['facts']['menu_setting_names']['value']
PROPERTY = int(FACTS['property'], 16)
ROWS_AT, RECORDS_AT = 0x14, 0x18        # the rows and records pointers of a table header


@pytest.fixture(scope='module')
def read():
    try:
        return xt4.curve_registry.firmware_reader('xe4-201')
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


def rows_of(read, table):
    return xt4.stock_rows(read, xt4.words(read, SYMBOLS[table] + ROWS_AT, 1)[0])


def setting_codes(read):
    table = xt4.words(read, SYMBOLS['setp_conv_tables'] + 4 * PROPERTY, 1)[0]
    codes, key = {}, 0
    while (row := xt4.words(read, table + 16 * key, 4))[0] != xt4.END:
        if xt4.NONE not in row[:3]:
            assert row[0] == key + 1
            codes[key] = row[2]
        key += 1
    return codes


def test_the_properties_are_the_named_film_settings():
    assert PROPERTY == NAMES['UI_SETP_FILM_SIM']
    header = (xt4.MODS / 'lib/films/three-film-choice/include/xe4-201/film_body_property.h').read_text()
    assert f'#define FILM_BODY_PROPERTY {PROPERTY:#x}u' in header
    for name in ('menu', 'fn'):
        children = FACTS['lists'][name]['children']
        assert int(children['0x12']['property'], 16) == NAMES['UI_SETP_FILM_SIM_ACROS']
        assert int(children['0x7']['property'], 16) == NAMES['UI_SETP_FILM_SIM_MONO']


def test_headers_name_the_property_the_rows_and_the_records(read):
    for spec in FACTS['lists'].values():
        expected = (SYMBOLS[spec['stem'] + '_rows'], SYMBOLS[spec['stem'] + '_resources'])
        for header in spec['headers']:
            assert xt4.words(read, SYMBOLS[header] + 4, 1)[0] & 0xffff == PROPERTY, header
            assert xt4.words(read, SYMBOLS[header] + ROWS_AT, 2) == expected, header
        rows = dict(rows_of(read, spec['headers'][0]))
        for key, child in spec['children'].items():
            assert rows[int(key, 16)] == SYMBOLS[child['table']]
            assert xt4.words(read, SYMBOLS[child['table']] + 4, 1)[0] & 0xffff == int(child['property'], 16)


def test_the_picker_has_twelve_rows_whose_stored_films_are_the_visibility_rows(read):
    """Ten films and the ACROS and MONOCHROME groups; the Q list holds the groups' filters inline."""
    codes = setting_codes(read)
    picker = [key for key, _ in rows_of(read, 'recmenu_fsim_table')]
    assert picker == [key for key, _ in rows_of(read, 'fn_fsim_table')] and len(picker) == 12
    filters = [key for name in ('acros', 'mono') for key, _ in rows_of(read, f'recmenu_fsim_{name}_table')]
    quick = [key for key, _ in rows_of(read, 'quickmenu_fsim_table')]
    assert (set(picker) - {0x12, 7}) | set(filters) == set(quick) == set(codes)
    assert max(codes) < xt4.FIRST
    rows = re.findall(r'\{ "([^"]+)", \{([^}]*)\}, \d+, \{([^}]*)\}, \d+(, 1)? \}', xt4.ROWS_C)
    stock = [(label, [int(v) for v in ids.split(',')], [int(v, 16) for v in keys.split(',')])
             for label, ids, keys, added in rows if not added]
    assert [keys[0] for _, _, keys in stock] == picker
    for label, ids, keys in stock:
        films = keys[1:] if len(keys) > 1 else keys
        assert [xt4.STORED[i] for i in ids] == [codes[key] for key in films], label


def test_the_label_words_vary_per_row_in_the_records(read):
    for spec in FACTS['lists'].values():
        rows = rows_of(read, spec['headers'][0])
        records = SYMBOLS[spec['stem'] + '_resources']
        own = [xt4.words(read, records + xt4.RECORD * n, 12) for n, (_, child) in enumerate(rows) if not child]
        for role, index in spec['words'].items():
            values = [record[index] for record in own]
            assert index < 0 or all(values) and len(set(values)) == len(values), (spec['stem'], role)
        assert spec['word_map'] == 'unverified'
