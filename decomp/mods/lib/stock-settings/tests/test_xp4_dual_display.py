"""The X-T3 5.11 dual_display_property and its INPUT setter, which lib/stock-settings/xp4 calls after an apply.

Stock's row applier (setp_apply_row) stores UI_SETP_SPLIT_DISPLAY and takes its default case, which leaves the INPUT
byte that setp_effective_get reads in REC as it was. input_sync_from_settings hands that byte the stored value with
setter(conv_lookup(property, setp_get(property, 0), 1, 3) & 0xff), and so does the library."""
import json
import struct
from pathlib import Path

import pytest

from tools.bringup import mod_target

ROOT = Path(__file__).resolve().parents[5]
TARGET = json.loads((ROOT / 'decomp/mods/targets/xt3-511.json').read_text())
PROPERTY = int(TARGET['dual_display_property'], 16)
SETTER = int(TARGET['symbols']['ui_input_set_two_screens_type'], 16)
INPUT = int(TARGET['symbols']['input_settings'], 16)
SYNC_CALL = 0x0102BC34          # in input_sync_from_settings
SETTER_STORE = 0x01004F8C
GETTER_REC_CASE = 0x01D5B048    # in setp_effective_get, ui_mode 3
APPLY_CASES, APPLY_FIRST, APPLY_DEFAULT = 0x01D4A970, 0xA, 0x01D534DC


@pytest.fixture(scope='module')
def words():
    from tools.bringup.locators.firmware_image import FirmwareImage
    try:
        image = FirmwareImage('xt3-511')
        image.read(SETTER, 4)
    except (OSError, ValueError, KeyError) as error:
        pytest.skip(f'xt3-511 firmware image unavailable: {error}')
    return lambda address, count: struct.unpack(f'<{count}I', image.read(address, count * 4))


def wide(word):
    """The register and the immediate of a movw or movt."""
    return (word >> 12) & 0xF, (word >> 4) & 0xF000 | word & 0xFFF


def call(word, address):
    assert word >> 24 == 0xEB
    offset = (word & 0xFFFFFF) - ((word & 0x800000) << 1)
    return address + 8 + offset * 4


def test_the_target_declares_the_split_display_property():
    names = json.loads((ROOT / 'fujimod/catalog/firmware/xt3/5.11/ui-setting-names.generated.json').read_text())
    assert names['ui_setting_names']['UI_SETP_SPLIT_DISPLAY'] == PROPERTY
    assert mod_target.declared_target_fields('xt3-511')['dual_display_property'] == TARGET['dual_display_property']


def test_stock_reflects_the_property_through_the_setter(words):
    code = words(SYNC_CALL, 9)
    assert wide(code[0]) == wide(code[5]) == (0, PROPERTY)
    assert call(code[1], SYNC_CALL + 4) == int(TARGET['symbols']['setp_get'], 16)
    assert code[2:5] == (0xE3A03003, 0xE3A02001, 0xE1A01000)  # mov r3, #3; mov r2, #1; mov r1, r0
    assert call(code[6], SYNC_CALL + 24) == int(TARGET['symbols']['conv_lookup'], 16)
    assert code[7] == 0xE6EF0070                              # uxtb r0, r0
    assert call(code[8], SYNC_CALL + 32) == SETTER


def test_the_setter_stores_the_byte_the_rec_getter_reads(words):
    low, high, store = words(SETTER_STORE, 3)
    assert wide(high)[1] << 16 | wide(low)[1] == INPUT
    assert store & 0xFFFFF000 == 0xE5C34000                   # strb r4, [r3, #offset]
    low, high, *code = words(GETTER_REC_CASE, 6)
    assert wide(high)[1] << 16 | wide(low)[1] == INPUT
    loads = [word for word in code if word & 0xFFFFF000 == 0xE5D11000]  # ldrb r1, [r1, #offset]
    assert [word & 0xFFF for word in loads] == [store & 0xFFF]


def test_the_row_applier_leaves_the_property_to_its_default_case(words):
    assert words(APPLY_CASES + 4 * (PROPERTY - APPLY_FIRST), 1) == (APPLY_DEFAULT,)
