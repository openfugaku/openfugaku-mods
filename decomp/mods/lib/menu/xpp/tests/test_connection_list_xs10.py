"""lib/menu's CONNECTION SETTING rows on the X-S10 3.11: where stock's key actions read the row, against the image.

menu_entries.c hooks two calls of ui_menu_get_current_entry_value, one in stock's action for RIGHT and one in its
action for MENU/OK. Each has to be the read that is compared with CONNECTION MODE's key, and has to be reached only
with the list's own property."""
import json
from pathlib import Path
import struct

import pytest

from decomp.mods.lib.films.xt3 import curve_registry

MODS = Path(__file__).resolve().parents[4]
FIRMWARE = 'xs10-311'
TARGET = json.loads((MODS / f'targets/{FIRMWARE}.json').read_text())
SYMBOLS = {name: int(address, 16) for name, address in TARGET['symbols'].items()}
MODE_KEY = int(TARGET['menu_layout']['section_lists']['connection']['rows']['mode'], 16)
CMP_R0_IMMEDIATE = 0xe3500000
CMP_R0_CONNECTION_PROPERTY = 0xe3500f6e       # cmp r0, #0x1b8

# action, hooked call, the branch taken when the open table's property is 0x1b8
ACTIONS = [(0x01fd3364, 'menu_connection_right_row_key_call', 0x01fd4d20),
           (0x01fd90c0, 'menu_connection_ok_row_key_call', 0x01fdaa1c)]


@pytest.fixture(scope='module')
def word():
    try:
        read = curve_registry.firmware_reader(FIRMWARE)
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))
    return lambda address: struct.unpack('<I', read(address, 4))[0]


def branch_target(address, instruction):
    offset = instruction & 0xffffff
    return address + 8 + 4 * (offset - (1 << 24) if offset & 0x800000 else offset)


@pytest.mark.parametrize('action, call, branch', ACTIONS)
def test_the_hooked_call_reads_the_row_for_connection_mode_s_case(word, action, call, branch):
    site = SYMBOLS[call]
    assert action < branch < site
    assert word(site) >> 24 == 0xeb
    assert branch_target(site, word(site)) == SYMBOLS['ui_menu_get_current_entry_value']
    assert word(site + 4) == CMP_R0_IMMEDIATE | MODE_KEY
    assert word(branch - 4) == CMP_R0_CONNECTION_PROPERTY
    assert word(branch) >> 24 == 0x0a
    assert branch_target(branch, word(branch)) == site
