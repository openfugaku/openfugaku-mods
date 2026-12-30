"""lib/menu-stock-choices' X-T3 5.11 readers (value_readers.c) against the image and a test build.

- The image holds the stock words the hook and the readers rely on: uilib_property_value's first
  two words (supported by FM_ARM32_LONG_ENTRY_ARGS), the calls of it returning to the two readers
  (each followed by `mov r4,r0`), and the 0x2fc remap path.
- Built for xt3-511: the long entry hook replaces uilib_property_value's first two words, and the
  body reader list stock_rows.c reads holds the two return addresses, zero-terminated."""
import json
import os
from pathlib import Path
import struct
import subprocess
import sys

import pytest

HERE = Path(__file__).resolve().parent
MODS = HERE.parents[2]
ROOT = MODS.parents[1]
from decomp.mods.lib.films.xt3 import curve_registry  # noqa: E402

SYMBOLS = {name: int(value, 16) for name, value in
           json.loads((MODS / 'targets/xt3-511.json').read_text())['symbols'].items()}
MOD = {
    'name': 'menu-stock-choices-xt3-readers-test',
    'description': 'X-T3 test mod linking lib/menu-stock-choices with its FILM SIMULATION binding',
    'targets': ['xt3-511'], 'sources': ['readers_test.c'],
    'libs': ['compiler-runtime', 'event', 'menu-stock-choices', 'menu-stock-choices/film-xt3', 'xpp-settings'],
    'audit': {'modes': ['REC', 'PLAY', 'SETUP_REC', 'SETUP_PLAY'],
              'persistent_writes': ['settings_bank0', 'settings_bank_slots'],
              'stock_reads': [{'data': f'xpp_stock_film_{name}_rows', 'reader': 'menu_table_boot_row_read'}
                              for name in ('menu', 'fn', 'quick')]},
}


def bl_target(address, word):
    assert word >> 24 == 0xeb, hex(word)
    offset = word & 0xffffff
    return address + 8 + ((offset - (1 << 24) if offset & 0x800000 else offset) << 2)


@pytest.fixture(scope='module')
def word():
    try:
        from decomp.tools.mod_sd_card_a7 import body_for_target
        image = body_for_target('xt3-511').card().stock_image('xt3-511')
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))
    return lambda address: struct.unpack_from('<I', image, address)[0]


def test_the_overlay_function_and_the_readers_are_the_stock_words(word):
    entry = SYMBOLS['uilib_property_value']
    assert [word(entry), word(entry + 4)] == [0xe92d4830, 0xe28db00c]      # push {r4,r5,r11,lr}; add r11,sp,#12
    for name in ('uilib_item_record_value_return', 'uilib_item_record_word_return'):
        ret = SYMBOLS[name]
        assert bl_target(ret - 4, word(ret - 4)) == entry
        assert word(ret) == 0xe1a04000                  # cpy r4, r0: only r0 of the answer is read
    assert bl_target(0x33e6908, word(0x33e6908)) == SYMBOLS['uilib_film_sim_direct']
    assert word(0x33e6900) == 0xe3500fbf                # cmp r0, #0x2fc
    assert word(0x33e6914) == 0xe3a00f99                # mov r0, #0x264


@pytest.fixture(scope='module')
def built(tmp_path_factory):
    work = tmp_path_factory.mktemp('xt3-readers')
    mod, output = work / 'mod', work / 'build'
    mod.mkdir()
    (mod / 'mod.json').write_text(json.dumps(MOD))
    (mod / 'readers_test.c').write_text('void readers_test(void) {}\n')
    env = dict(os.environ, FUJIMOD_SHA='abcdef0', FUJIMOD_DATE='2026-01-01')
    result = subprocess.run([sys.executable, str(ROOT / 'decomp/tools/mod.py'), 'build', '--mod', str(mod),
                             '--target', 'xt3-511', '--out', str(output)], env=env, capture_output=True, text=True)
    if result.returncode:
        pytest.fail(result.stdout + result.stderr)
    return json.loads((output / 'manifest.json').read_text()), output


@pytest.mark.requires_mod_image
def test_the_hook_and_the_reader_list_are_built(built):
    manifest, output = built
    symbols = {k: int(v, 16) for k, v in manifest['symbols'].items()}
    entry = SYMBOLS['uilib_property_value']
    hook, = [w for w in manifest['words'] if int(w['address'], 16) == entry]
    assert (hook['old'], hook['kind'], hook['name']) == ('0xe92d4830', 'long-branch', 'uilib_property_value_hook_entry')
    at = symbols['xpp_menu_stock_body_readers']
    region, = [r for r in manifest['regions'] if 0 <= at - int(r['address'], 16) < r['size']]
    readers = struct.unpack_from('<3I', (output / region['file']).read_bytes(), at - int(region['address'], 16))
    assert readers == (SYMBOLS['uilib_item_record_value_return'], SYMBOLS['uilib_item_record_word_return'], 0)
