"""lib/menu-stock-choices' X-S10 3.11 readers (value_readers.c) against the unit and a test build,
as ../xt4-212/test_value_readers.py checks the X-T4 2.12's.

- The located rows (located against the X-T4's, locators "+xt4") hold the stock words the hook and
  the readers rely on: uilib_property_value's first two words (supported by
  FM_ARM32_LONG_ENTRY_ARGS), the calls of it returning to the three readers (each followed by
  `mov r4, r0; mov r2, r0`), every such site of the unit, and its FILM SIMULATION path: property
  0x446 read as 0x449 while property 0x384 is 0x20, through the located setp_get_live64.
The hook and reader list a build places are the X-T4 test's build check; this file reads no build."""
import json
from pathlib import Path
import struct

import pytest

HERE = Path(__file__).resolve().parent
MODS = HERE.parents[2]
ROOT = MODS.parents[1]
from tools import firmware_registry as registry  # noqa: E402
from tools import firmware_registry, stock_facts

UNIT = 'stream-00b40274'
ROWS = json.loads(stock_facts.firmware_file(firmware_registry.load('xs10-311'), 'facts.json').read_text())['facts']['mod_symbols']['value']['symbols']
READERS = ('uilib_item_record_value_return', 'uilib_item_record_value_return_first', 'uilib_item_record_word_return')
# mov r0, #0x384; bl setp_get_live64; cmp r1, #0; cmpeq r0, #0x20; movweq r0, #0x449; movwne r0, #0x446;
# bl setp_get_live64 (None: the calls)
FILM_PATH = (0xE3A00FE1, None, 0xE3510000, 0x03500020, 0x03000449, 0x13000446, None)
def bl_target(address, word):
    assert word >> 24 == 0xeb, hex(word)
    offset = word & 0xffffff
    return address + 8 + ((offset - (1 << 24) if offset & 0x800000 else offset) << 2)


@pytest.fixture(scope='module')
def word():
    try:
        regions = list(registry.regions(registry.load('xs10-311'), UNIT))
    except (OSError, KeyError, ValueError, registry.RegistryError) as error:
        pytest.skip(f'X-S10 {UNIT} not materialized: {error}')

    def read(address):
        for base, data in regions:
            if base <= address < base + len(data):
                return struct.unpack_from('<I', data, address - base)[0]
        raise KeyError(f'{address:#x} is not in {UNIT}')
    return read


def test_the_readers_and_the_hooked_function_are_located_rows():
    for name in ('uilib_property_value', *READERS):
        assert ROWS[name]['unit'] == UNIT and ROWS[name]['reference_firmware'] == 'xt3-511', name
    assert ROWS['uilib_property_value']['locator'] == 'xp4_site_callees+xt4'
    assert ROWS['uilib_item_record_word_return']['locator'] == 'xp4_site_callees+xt4'
    assert ROWS['uilib_item_record_value_return']['locator'] == 'xp4_sibling_units+xt4'
    assert ROWS['uilib_item_record_value_return_first']['locator'] == 'xp4_sibling_units+xt4'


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
    body = siblings.Body('xs10-311', UNIT)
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
    compares = [k for k in range(len(raw) - 2) if list(raw[k:k + 2]) == [0xe3003446, 0xe1500003]]   # movw r3, #0x446; cmp r0, r3
    assert len(compares) == 1 and raw[compares[0] + 2] >> 24 == 0x0a        # beq to the film path
