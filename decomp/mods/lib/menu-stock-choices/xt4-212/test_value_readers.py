"""lib/menu-stock-choices' X-T4 2.12 readers (value_readers.c) against the unit and a test build.

- The located rows hold the stock words the hook and the readers rely on: uilib_property_value's
  first two words (supported by FM_ARM32_LONG_ENTRY_ARGS), the calls of it returning to the two readers
  (each followed by `mov r4, r0; mov r2, r0`), and its FILM SIMULATION path: property 0x42e read
  as 0x431 while property 0x371 is 0x20, through the located setp_get_live64.
- Built for xt4-212: the long entry hook replaces uilib_property_value's first word, and the body
  reader list stock_rows.c reads holds the two return addresses, zero-terminated."""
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
from tools import firmware_registry as registry  # noqa: E402
from tools import firmware_registry, stock_facts

UNIT = 'stream-00ae0274'
ROWS = json.loads(stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'facts.json').read_text())['facts']['mod_symbols']['value']['symbols']
READERS = ('uilib_item_record_value_return', 'uilib_item_record_word_return')
# movw r0, #0x371; bl setp_get_live64; cmp r1, #0; cmpeq r0, #0x20; movweq r0, #0x431; movwne r0, #0x42e;
# bl setp_get_live64 (None: the calls)
FILM_PATH = (0xE3000371, None, 0xE3510000, 0x03500020, 0x03000431, 0x1300042E, None)
MOD = {
    'name': 'menu-stock-choices-xt4-readers-test',
    'description': 'X-T4 test mod linking lib/menu-stock-choices with its FILM SIMULATION binding',
    'targets': ['xt4-212'], 'sources': ['readers_test.c'],
    'libs': ['compiler-runtime', 'event', 'menu-stock-choices', 'menu-stock-choices/film-xt4', 'xpp-settings'],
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
        regions = list(registry.regions(registry.load('xt4-212'), UNIT))
    except (OSError, KeyError, ValueError, registry.RegistryError) as error:
        pytest.skip(f'X-T4 {UNIT} not materialized: {error}')

    def read(address):
        for base, data in regions:
            if base <= address < base + len(data):
                return struct.unpack_from('<I', data, address - base)[0]
        raise KeyError(f'{address:#x} is not in {UNIT}')
    return read


def test_the_readers_and_the_hooked_function_are_located_rows():
    for name in ('uilib_property_value', *READERS):
        assert ROWS[name]['unit'] == UNIT and ROWS[name]['reference_firmware'] == 'xt3-511', name
    assert ROWS['uilib_property_value']['locator'] == 'xp4_site_callees'
    assert ROWS['uilib_item_record_word_return']['locator'] == 'xp4_site_callees'
    assert ROWS['uilib_item_record_value_return']['locator'] == 'xp4_sibling_units'


def test_the_overlay_function_and_the_readers_are_the_stock_words(word):
    entry = ROWS['uilib_property_value']['address']
    assert [word(entry), word(entry + 4)] == [0xe92d4830, 0xe28db00c]      # push {r4,r5,r11,lr}; add r11,sp,#12
    for name in READERS:
        ret = ROWS[name]['address']
        assert bl_target(ret - 4, word(ret - 4)) == entry, name
        assert [word(ret), word(ret + 4)] == [0xe1a04000, 0xe1a02000], name     # mov r4, r0; mov r2, r0


def test_the_film_read_is_redirected_only_through_property_0x371(word):
    """The one FILM SIMULATION redirect in uilib_property_value, as value_readers.c assumes."""
    from tools.bringup.locators import xp4_sibling_symbols as siblings
    entry, live = ROWS['uilib_property_value']['address'], ROWS['setp_get_live64']['address']
    body = siblings.Body('xt4-212', UNIT)
    shape = body.shape(entry)
    raw, sites = shape['raw'], shape['sites']
    found = [n for n in range(len(raw) - len(FILM_PATH))
             if all(w is None or raw[n + k] == w for k, w in enumerate(FILM_PATH))]
    assert len(found) == 1
    n = found[0]
    for k in (1, 6):
        assert bl_target(sites[n + k], raw[n + k]) == live
    assert raw[n - 3] >> 24 == 0xeb and raw[n - 2] == 0xe3500001            # bl film-direct test; cmp r0, #1
    assert word(sites[n]) == raw[n]
    compares = [k for k in range(len(raw) - 2) if list(raw[k:k + 2]) == [0xe300342e, 0xe1500003]]   # movw r3, #0x42e; cmp r0, r3
    assert len(compares) == 1 and raw[compares[0] + 2] >> 24 == 0x0a        # beq to the film path


@pytest.fixture(scope='module')
def built(tmp_path_factory):
    work = tmp_path_factory.mktemp('xt4-readers')
    mod, output = work / 'mod', work / 'build'
    mod.mkdir()
    (mod / 'mod.json').write_text(json.dumps(MOD))
    (mod / 'readers_test.c').write_text('void readers_test(void) {}\n')
    env = dict(os.environ, FUJIMOD_SHA='abcdef0', FUJIMOD_DATE='2026-01-01')
    result = subprocess.run([sys.executable, str(ROOT / 'decomp/tools/mod.py'), 'build', '--mod', str(mod),
                             '--target', 'xt4-212', '--out', str(output)], env=env, capture_output=True, text=True)
    if result.returncode:
        pytest.fail(result.stdout + result.stderr)
    return json.loads((output / 'manifest.json').read_text()), output


@pytest.mark.timeout(900)
@pytest.mark.requires_mod_image
def test_the_hook_and_the_reader_list_are_built(built):
    manifest, output = built
    symbols = {k: int(v, 16) for k, v in manifest['symbols'].items()}
    entry = ROWS['uilib_property_value']['address']
    hook, = [w for w in manifest['words'] if int(w['address'], 16) == entry]
    assert (hook['old'], hook['kind'], hook['name']) == ('0xe92d4830', 'long-branch', 'uilib_property_value_hook_entry')
    at = symbols['xpp_menu_stock_body_readers']
    region, = [r for r in manifest['regions'] if 0 <= at - int(r['address'], 16) < r['size']]
    readers = struct.unpack_from('<3I', (output / region['file']).read_bytes(), at - int(region['address'], 16))
    assert readers == (*(ROWS[name]['address'] for name in READERS), 0)
