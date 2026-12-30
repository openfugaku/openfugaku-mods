"""The FILM SIMULATION guide's stock record (menu.STOCK_FILMS, read from stock's own screens on a stock boot)
against the X-S10 3.11 image and the picker's facts.

- Every recorded byte is the first word of the film's row in the setting-code table of UI_SETP_FILM_SIM and of its
  ACROS and MONOCHROME filter settings (setp_conv_tables), the word stock's applier stores for a row key. The
  record was taken from the screens, not from this table: the test says the two agree, so a guide that passes
  reads what both stock's screens and stock's table give.
- The record names every film stock's I.Q. picker lists (the image's rows of the tables
  lib/menu-stock-choices/film-xt4 xs10-311/menu_tables.json names, with the filter rows of the ACROS and
  MONOCHROME groups) and no other key.
- Each filter group's remembered-filter byte is named for exactly that group's rows.
- No recorded key reaches the keys of the films film-sims adds.
- The films the filter guide names are what it says: ACROS and MONOCHROME are the first rows of their groups'
  filter lists, the two ACROS filters are rows of the ACROS list, and SEPIA is a film of no group."""
import json
from pathlib import Path
import struct

import pytest

from . import menu
from decomp.mods.lib.films.xt3 import curve_registry
from tools import firmware_registry, stock_facts

MODS = Path(__file__).resolve().parents[3]
ROOT = MODS.parents[1]
TABLES = json.loads((MODS / 'lib/menu-stock-choices/film-xt4/xs10-311/menu_tables.json').read_text())
LOCATED = json.loads(stock_facts.firmware_file(firmware_registry.load('xs10-311'), 'facts.json').read_text())['facts']
SYMBOLS = {name: row['address'] for name, row in LOCATED['mod_symbols']['value']['symbols'].items()}
NONE, END = 0x7ffffffe, 0xffff


@pytest.fixture(scope='module')
def read():
    try:
        return curve_registry.firmware_reader('xs10-311')
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


def stored_words(read, property_):
    """{row key: the word stock stores} of a property's setting-code table: rows {stored, code, film, remote} indexed
    by the row key, separators all NONE, ended by an all-0xffff row."""
    table = struct.unpack('<I', read(SYMBOLS['setp_conv_tables'] + 4 * property_, 4))[0]
    words, key = {}, 0
    while (first := struct.unpack('<I', read(table + 16 * key, 4))[0]) != END:
        if first != NONE:
            words[key] = first
        key += 1
    return words


def rows(read, at):
    keys = []
    while (key := struct.unpack('<I', read(at + 8 * len(keys), 4))[0]) != NONE:
        keys.append(key)
    return keys


def picker(read):
    """(the I.Q. picker's film keys, {filter property: its group's row keys}) from the image's tables."""
    spec = TABLES['lists']['menu']
    groups = {int(key, 16): child for key, child in spec['children'].items()}
    films = [key for key in rows(read, SYMBOLS[spec['stem'] + '_rows']) if key not in groups]
    filters = {int(child['property'], 16):
               rows(read, struct.unpack('<I', read(SYMBOLS[child['table']] + 0x14, 4))[0])
               for child in groups.values()}
    return films, filters


def test_the_record_is_what_the_setting_code_tables_store(read):
    names = LOCATED['menu_setting_names']['value']
    film, acros, mono = names['UI_SETP_FILM_SIM'], names['UI_SETP_FILM_SIM_ACROS'], names['UI_SETP_FILM_SIM_MONO']
    films, filters = picker(read)
    words = stored_words(read, film)
    assert {key: words[key] for key in films} == {key: menu.STOCK_FILMS[key] for key in films}
    for property_ in (acros, mono):
        words = stored_words(read, property_)
        assert {key: words[key] for key in filters[property_]} == \
            {key: menu.STOCK_FILMS[key] for key in filters[property_]}


def test_the_record_names_every_stock_film_and_no_other(read):
    films, filters = picker(read)
    listed = films + [key for keys in filters.values() for key in keys]
    assert sorted(listed) == sorted(menu.STOCK_FILMS) and len(set(listed)) == len(listed)
    assert len(set(menu.STOCK_FILMS.values())) == len(menu.STOCK_FILMS)
    assert max(menu.STOCK_FILMS) < menu.FIRST_ADDED_FILM


def test_each_filter_byte_is_named_for_its_groups_rows(read):
    names = LOCATED['menu_setting_names']['value']
    _, filters = picker(read)
    assert sorted(sorted(keys) for keys in menu.STOCK_FILTER_BYTES.values()) == \
        sorted(sorted(filters[names[name]]) for name in ('UI_SETP_FILM_SIM_ACROS', 'UI_SETP_FILM_SIM_MONO'))
    assert menu.STOCK_FILM_BYTE not in menu.STOCK_FILTER_BYTES


def test_the_filter_guide_names_group_rows_and_a_film_of_no_group(read):
    names = LOCATED['menu_setting_names']['value']
    films, filters = picker(read)
    acros, mono = filters[names['UI_SETP_FILM_SIM_ACROS']], filters[names['UI_SETP_FILM_SIM_MONO']]
    assert acros[0] == menu.ACROS and mono[0] == menu.MONOCHROME
    assert {menu.ACROS_YE, menu.ACROS_R} <= set(acros[1:])
    assert menu.SEPIA in films and menu._filter_byte(menu.SEPIA) is None
    assert menu._filter_byte(menu.ACROS_R) == menu._filter_byte(menu.ACROS) != menu._filter_byte(menu.MONOCHROME)
