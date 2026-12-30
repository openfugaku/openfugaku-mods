"""lib/menu-stock-choices/film-movie's X-E4 2.01 binding (film_movie.c) against the image.

The image holds five table headers of UI_SETP_FILM_SIM_MOVIE and the binding repoints each. Their lists
are the stills FILM SIMULATION lists under the movie property: equal keys, stored films and label words."""
import json
from pathlib import Path
import re
import struct

import pytest

from tools import firmware_registry as registry
from tools import stock_facts

HERE = Path(__file__).resolve().parent
SOURCE = (HERE / 'film_movie.c').read_text()
SYMBOLS = {name: int(value, 16) for name, value in
           json.loads((registry.ROOT / 'decomp/mods/targets/xe4-201.json').read_text())['symbols'].items()}
NAMES = json.loads(stock_facts.firmware_file(registry.load('xe4-201'), 'facts.json').read_text())['facts']['menu_setting_names']['value']
END, CODES_END, RECORD = 0x7ffffffe, 0xffff, 0x30
STEMS = {'recmenu_fsim': 'menu', 'fn_fsim': 'fn', 'quickmenu_fsim': 'quick'}


@pytest.fixture(scope='module')
def sections():
    try:
        return registry.mapped_regions(registry.load('xe4-201'))
    except (OSError, KeyError, ValueError, registry.RegistryError) as error:
        pytest.skip(f'xe4-201 is not materialized: {error}')


@pytest.fixture(scope='module')
def words(sections):
    def read(address, count):
        for base, data in sections:
            if base <= address <= base + len(data) - 4 * count:
                return struct.unpack_from(f'<{count}I', data, address - base)
        raise KeyError(hex(address))
    return read


def rows(words, at):
    found = []
    while (row := words(at + 8 * len(found), 2))[0] != END:
        found.append(row)
    return found


def codes(words, name):
    at, found = words(SYMBOLS['setp_conv_tables'] + 4 * NAMES[name], 1)[0], []
    while (row := words(at + 16 * len(found), 4))[0] != CODES_END:
        found.append(row)
    return found


def test_the_binding_repoints_every_header_of_the_movie_property(sections, words):
    prop = NAMES['UI_SETP_FILM_SIM_MOVIE']
    assert f'XPP_STOCK_BINDING(film_simulation_movie, {prop:#x}, lists);' in SOURCE
    lists = {(SYMBOLS[f'{stem}_movie_rows'], SYMBOLS[f'{stem}_movie_resources']) for stem in STEMS}
    headers = {base + at for base, data in sections for at in range(0, len(data) - 0x1c, 4)
               if struct.unpack_from('<I', data, at + 4)[0] == prop
               and struct.unpack_from('<2I', data, at + 0x14) in lists}
    bound = {SYMBOLS[name] for name in re.findall(r'FM_HOOK_WORD\(\(unsigned int\)(\w+) \+ XPP_MENU_ROWS_OFFSET', SOURCE)}
    assert len(headers) == 5 and bound == headers


def test_the_movie_lists_are_the_stills_lists(words):
    assert codes(words, 'UI_SETP_FILM_SIM_MOVIE') == codes(words, 'UI_SETP_FILM_SIM')
    for stem, name in STEMS.items():
        movie, stills = (rows(words, SYMBOLS[f'{stem}{kind}_rows']) for kind in ('_movie', ''))
        assert [key for key, _ in movie] == [key for key, _ in stills], stem
        children = {key: child for key, child in movie if child}
        if children:
            assert children == {0x12: SYMBOLS[f'{stem}_acros_movie_table'], 7: SYMBOLS[f'{stem}_mono_movie_table']}
        restated = re.search(rf'xpp_stock_film_movie_{name}_rows\[(\d+) \+ EXTRA \+ 1\] = \{{(.*?)XPP_STOCK_ROW_END', SOURCE, re.S)
        assert int(restated.group(1)) == len(movie)
        assert [int(key, 16) for key in re.findall(r'\{ (0x[0-9a-f]+),', restated.group(2))] == [key for key, _ in movie]
        for n in range(len(movie)):
            left, right = (words(SYMBOLS[f'{stem}{kind}_resources'] + RECORD * n, 5) for kind in ('_movie', ''))
            assert left[1:] == right[1:], (stem, n)
