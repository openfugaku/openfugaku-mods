"""lib/menu-stock-choices/film-xt3 against the X-T3 5.11 image (../menu_tables.json, ../film.generated.c).

- The restated stock rows of the I.Q. picker, the Fn chooser, the custom-setting editor's picker and the Q list equal the image's,
  row for row, children included, and end there with the room for the extra rows.
- Every header of the lists points at the rows and 0x30-byte records the facts name, and each
  header's id is its index in the table array.
- Every header of FILM SIMULATION (property 0x2fc) is bound.
- The label words are per-row words of the image's records (the Q list's word map is marked
  unverified in the facts: only its per-row variation is checked).
- Built for xt3-511 with a test mod: the SD card words repoint each header's rows (+0x14) and
  records (+0x18) at the copies, and the copies hold the restated rows."""
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys

import pytest

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
MODS = LIB.parents[2]
ROOT = MODS.parents[1]
from decomp.mods.lib.films.xt3 import curve_registry  # noqa: E402

FACTS = json.loads((LIB / 'menu_tables.json').read_text())
TARGET = json.loads((MODS / 'targets/xt3-511.json').read_text())
SYMBOLS = {name: int(value, 16) for name, value in TARGET['symbols'].items()}
LAYOUT = TARGET['menu_layout']
FIELD = {f['name']: int(f['offset']) for f in LAYOUT['table_header']['fields']}
ROW_END = int(LAYOUT['row_end'], 16)
ARRAY = int(LAYOUT['table_array'], 16)
PROPERTY = int(FACTS['property'], 16)
ICON = (0xff000000, 0xff000fff)
RECORD = 0x30
MOD = HERE / 'film_test'


@pytest.fixture(scope='module')
def read():
    try:
        return curve_registry.firmware_reader('xt3-511')
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


def words(read, address, count):
    return struct.unpack(f'<{count}I', read(address, 4 * count))


def stock_rows(read, stem):
    rows, at = [], SYMBOLS[stem + '_rows']
    while (key := words(read, at, 1)[0]) != ROW_END:
        rows.append((key, words(read, at + 4, 1)[0]))
        at += 8
    return rows


def test_the_facts_name_the_image_tables(read):
    for name, spec in FACTS['lists'].items():
        for symbol in spec['headers']:
            at = SYMBOLS[symbol]
            ident = words(read, at + FIELD['id'], 1)[0]
            assert words(read, ARRAY + 4 * ident, 1)[0] == at, symbol
            assert struct.unpack('<H', read(at + FIELD['property'], 2))[0] == PROPERTY, symbol
            assert words(read, at + FIELD['rows'], 2) == (SYMBOLS[spec['stem'] + '_rows'],
                                                          SYMBOLS[spec['stem'] + '_resources']), symbol
        for key, child in spec['children'].items():
            at = SYMBOLS[child['table']]
            assert words(read, ARRAY + 4 * words(read, at + FIELD['id'], 1)[0], 1)[0] == at
            assert struct.unpack('<H', read(at + FIELD['property'], 2))[0] == int(child['property'], 16)
            assert [c for k, c in stock_rows(read, spec['stem']) if k == int(key, 16)] == [at]


def test_stock_rows(read):
    keys = {name: [k for k, _ in stock_rows(read, spec['stem'])] for name, spec in FACTS['lists'].items()}
    assert keys['menu'] == keys['fn'] == keys['csave'] == [0, 3, 1, 0xe, 0xd, 0xc, 0xf, 0x10, 7, 5]
    assert keys['quick'] == [0, 3, 1, 0xe, 0xd, 0xc, 0xf, 0x11, 0x13, 0x12, 0x14, 8, 0xa, 9, 0xb, 5]
    assert dict(stock_rows(read, 'recmenu_fsim'))[0x10] == 0x137c238
    assert dict(stock_rows(read, 'recmenu_fsim'))[7] == 0x137c810


def test_every_film_simulation_table_is_bound(read):
    found = set()
    for ident in range(964):
        at = words(read, ARRAY + 4 * ident, 1)[0]
        if struct.unpack('<H', read(at + FIELD['property'], 2))[0] == PROPERTY:
            found.add(at)
    bound = {SYMBOLS[h] for spec in FACTS['lists'].values() for h in spec['headers']}
    assert bound == found
    assert 'csave_fsim_table' in {h for spec in FACTS['lists'].values() for h in spec['headers']}


def test_extra_rows_are_the_added_and_card_films():
    header = (MODS / 'lib/film-engine/xp4/single-latch/include/film_xt3.h').read_text()
    count, cards = (int(re.search(rf'#define {name}\s+(\d+)', header).group(1))
                    for name in ('XT3_FILM_COUNT', 'XT3_FILM_CARDS'))
    assert FACTS['extra_rows'] == count + cards == 15


def test_label_words_are_per_row_words(read):
    for name, spec in FACTS['lists'].items():
        rows = stock_rows(read, spec['stem'])
        records = [words(read, SYMBOLS[spec['stem'] + '_resources'] + RECORD * n, 12) for n in range(len(rows))]
        plain = [n for n, (_, child) in enumerate(rows) if not child]
        w = spec['words']
        for word in w.values():
            if word >= 0:
                assert len({r[word] for r in records}) > 1, (name, word)
        for word in (w['text'], w['second']):
            if word >= 0:
                assert all(records[n][word] and not ICON[0] <= records[n][word] <= ICON[1] for n in plain), (name, word)
        for word in (w['icon'], w['tile'], w['badge']):
            # The list-column badge is zero in the Fn chooser, so it is not declared there.
            if word >= 0:
                assert all(ICON[0] <= records[n][word] <= ICON[1] for n in plain), (name, word)
    assert FACTS['lists']['quick']['word_map'] == 'unverified'


def generated_rows():
    text = (LIB / 'film.generated.c').read_text()
    out = {}
    for array, body in re.findall(r'struct xpp_stock_row (xpp_stock_film_\w+_rows)\[[^\]]*\] = \{\s*(.*?)\};', text, re.S):
        out[array] = re.findall(r'\{ (0x[0-9a-f]+|XPP_STOCK_ROW_END), (0|\(unsigned int\)\w+) \}', body)
    return out


def test_generated_rows_equal_the_image(read):
    generated = generated_rows()
    assert set(generated) == {f'xpp_stock_film_{n}_rows' for n in FACTS['lists']}
    for name, spec in FACTS['lists'].items():
        restated = [(int(k, 16) if k != 'XPP_STOCK_ROW_END' else ROW_END,
                     SYMBOLS[c.split(')')[1]] if c != '0' else 0)
                    for k, c in generated[f'xpp_stock_film_{name}_rows']]
        assert restated == stock_rows(read, spec['stem']) + [(ROW_END, 0)], name


@pytest.fixture(scope='module')
def built(tmp_path_factory):
    work = tmp_path_factory.mktemp('xt3-film-menu')
    mod, output = work / 'film_test', work / 'build'
    shutil.copytree(MOD, mod)
    env = dict(os.environ, FUJIMOD_SHA='abcdef0', FUJIMOD_DATE='2026-01-01')
    result = subprocess.run([sys.executable, str(ROOT / 'decomp/tools/mod.py'), 'build', '--mod', str(mod),
                             '--target', 'xt3-511', '--out', str(output)], env=env, capture_output=True, text=True)
    if result.returncode:
        pytest.fail(result.stdout + result.stderr)
    return json.loads((output / 'manifest.json').read_text()), output


@pytest.mark.requires_mod_image
def test_card_words_repoint_the_headers_at_the_copies(read, built):
    manifest, output = built
    symbols = {k: int(v, 16) for k, v in manifest['symbols'].items()}
    regions = [(int(r['address'], 16), (output / r['file']).read_bytes()) for r in manifest['regions']]

    def region_holding(address, size):
        # Writable mod data lives in the data region, not the code region.
        hits = [(o, d) for o, d in regions if o <= address and address + size <= o + len(d)]
        assert len(hits) == 1, hex(address)
        return hits[0]

    word_of = {int(w['address'], 16): w for w in manifest['words']}
    for name, spec in FACTS['lists'].items():
        stock = stock_rows(read, spec['stem'])
        count = len(stock)
        rows_address = symbols[f'xpp_stock_film_{name}_rows']
        origin, data = region_holding(rows_address, 8 * count + 8)
        rows = struct.unpack_from(f'<{2 * count + 2}I', data, rows_address - origin)
        assert list(rows) == [v for row in stock for v in row] + [ROW_END, 0], name
        for header in spec['headers']:
            for offset, old, new in ((FIELD['rows'], spec['stem'] + '_rows', f'xpp_stock_film_{name}_rows'),
                                     (FIELD['resources'], spec['stem'] + '_resources', f'xpp_stock_film_{name}_records')):
                word = word_of[SYMBOLS[header] + offset]
                assert (int(word['old'], 16), int(word['new'], 16)) == (SYMBOLS[old], symbols[new]), header
    assert symbols['xpp_stock_list_film_simulation']
