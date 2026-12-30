"""lib/menu-stock-choices' X-E4 2.01 readers (value_readers.c) against UILIB overlay bank 0.

The declared readers are every call of uilib_property_value in the bank whose value then looks an item
record up (`mov r4, r0; mov r2, r0`), and the function's FILM SIMULATION redirect is the X-T4's with
the X-E4's property numbers. Addresses are the target's symbols."""
import json
from pathlib import Path
import re
import struct

import pytest

from tools import firmware_registry as registry
from tools.bringup.locators import xp4_focal_graphics_abi as graphics

HERE = Path(__file__).resolve().parent
SYMBOLS = {name: int(value, 16) for name, value in
           json.loads((registry.ROOT / 'decomp/mods/targets/xe4-201.json').read_text())['symbols'].items()}
SOURCE = (HERE / 'value_readers.c').read_text()
# movw r0, #0x372; bl setp_get_live64; cmp r1, #0; cmpeq r0, #0x20; moveq r0, #0x430; movwne r0, #0x42d;
# bl setp_get_live64 (None: the calls)
FILM_PATH = (0xE3000372, None, 0xE3510000, 0x03500020, 0x03A00E43, 0x1300042D, None)
FUNCTION_WORDS = 450


def bl_target(address, word):
    assert word >> 24 == 0xeb, hex(word)
    offset = word & 0xffffff
    return address + 8 + ((offset - (1 << 24) if offset & 0x800000 else offset) << 2)


@pytest.fixture(scope='module')
def overlay():
    """(base, words) of the overlay bank the drawing code runs from."""
    try:
        image = graphics._load_overlay_bank0(registry.load('xe4-201'))
    except (OSError, KeyError, ValueError, registry.RegistryError) as error:
        pytest.skip(f'X-E4 overlay bank 0 is not materialized: {error}')
    return image.address, struct.unpack(f'<{len(image.data) // 4}I', image.data[:len(image.data) // 4 * 4])


def test_the_declared_readers_are_every_item_record_read_of_the_bank(overlay):
    base, words = overlay
    entry = SYMBOLS['uilib_property_value']
    first = (entry - base) // 4
    assert words[first:first + 2] == (0xe92d4830, 0xe28db00c)               # push {r4,r5,r11,lr}; add r11,sp,#12
    sites = {base + 4 * (n + 1) for n in range(len(words) - 2)
             if words[n] >> 24 == 0xeb and words[n + 1:n + 3] == (0xe1a04000, 0xe1a02000)
             and bl_target(base + 4 * n, words[n]) == entry}
    declared = re.findall(r'\(unsigned int\)(uilib_\w+)', SOURCE)
    assert len(declared) == 3 and {SYMBOLS[name] for name in declared} == sites


def test_the_film_read_is_redirected_only_through_property_0x372(overlay):
    base, words = overlay
    first = (SYMBOLS['uilib_property_value'] - base) // 4
    raw = words[first:first + FUNCTION_WORDS]
    at = lambda n: base + 4 * (first + n)
    n, = [n for n in range(len(raw) - len(FILM_PATH))
          if all(w is None or raw[n + k] == w for k, w in enumerate(FILM_PATH))]
    for k in (1, 6):
        assert bl_target(at(n + k), raw[n + k]) == SYMBOLS['setp_get_live64']
    assert bl_target(at(n - 3), raw[n - 3]) == SYMBOLS['uilib_film_sim_direct'] and raw[n - 2] == 0xe3500001
    for constant in ('FILM_SIM = 0x42d', 'FILM_SIM_MOVIE = 0x430', 'SOURCE_PROPERTY = 0x372', 'SOURCE_OTHER = 0x20'):
        assert constant in SOURCE
