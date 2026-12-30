"""The X-S10 3.11, X-T3 5.11 and X-T4 2.12 setp_property_limit: one past the last property id the checked getter dispatches.

setp_effective_get (0x02107d54) keeps the id in r4 and dispatches with `sub r3, r4, #0xe; cmp r3, #N;
ldrls pc, [pc, r3, lsl #2]`: ids 0xe..0xe + N reach the jump table, so the bound lib/stock-settings/xp4
refuses from is 0xe + N + 1."""
import json
import struct
from pathlib import Path

import pytest

from tools.bringup import mod_target

ROOT = Path(__file__).resolve().parents[5]
GETTER = 0x02107D54
SUB_R3_R4_0XE = 0xE244300E
CMP_R3_IMM = 0xE3530000
LDRLS_PC_JUMP = 0x979FF103


def test_the_xs10_target_declares_its_getter_bound():
    target = json.loads((ROOT / 'decomp/mods/targets/xs10-311.json').read_text())
    declared = mod_target.declared_target_fields('xs10-311')
    assert declared['setp_property_limit'] == target['setp_property_limit'] == '0x7bf'


def test_the_xs10_getter_dispatches_through_0x7be():
    from tools.bringup.locators.firmware_image import FirmwareImage
    try:
        image = FirmwareImage('xs10-311')
        words = struct.unpack('<13I', image.read(GETTER, 13 * 4))
    except (OSError, ValueError, KeyError) as error:
        pytest.skip(f'xs10-311 firmware image unavailable: {error}')
    sub, cmp, jump = words[10:13]
    assert (sub, cmp & 0xFFFFF000, jump) == (SUB_R3_R4_0XE, CMP_R3_IMM, LDRLS_PC_JUMP)
    rotate, immediate = (cmp >> 8) & 0xF, cmp & 0xFF
    bound = (immediate >> (2 * rotate)) | (immediate << (32 - 2 * rotate)) & 0xFFFFFFFF
    assert bound == 0x7B0
    target = json.loads((ROOT / 'decomp/mods/targets/xs10-311.json').read_text())
    assert int(target['setp_property_limit'], 16) == 0xE + bound + 1


XT3_GETTER = 0x01D55228
SUB_R3_R0_0XE = 0xE240300E


def test_the_xt3_target_declares_its_getter_bound():
    target = json.loads((ROOT / 'decomp/mods/targets/xt3-511.json').read_text())
    declared = mod_target.declared_target_fields('xt3-511')
    assert declared['setp_property_limit'] == target['setp_property_limit'] == '0x60f'


def test_the_xt3_getter_dispatches_through_0x60e():
    """The X-T3 5.11 keeps the id in r0: ids 0xe..0x60e reach the jump table, FLASH FUNCTION SETTING (0x60b) too."""
    from tools.bringup.locators.firmware_image import FirmwareImage
    try:
        image = FirmwareImage('xt3-511')
        words = struct.unpack('<9I', image.read(XT3_GETTER, 9 * 4))
    except (OSError, ValueError, KeyError) as error:
        pytest.skip(f'xt3-511 firmware image unavailable: {error}')
    sub, cmp, jump = words[6:9]
    assert (sub, cmp & 0xFFFFF000, jump) == (SUB_R3_R0_0XE, CMP_R3_IMM, LDRLS_PC_JUMP)
    rotate, immediate = (cmp >> 8) & 0xF, cmp & 0xFF
    bound = (immediate >> (2 * rotate)) | (immediate << (32 - 2 * rotate)) & 0xFFFFFFFF
    assert bound == 0x600
    target = json.loads((ROOT / 'decomp/mods/targets/xt3-511.json').read_text())
    assert int(target['setp_property_limit'], 16) == 0xE + bound + 1


XT4_GETTER = 0x0205DB58


def test_the_xt4_target_declares_its_getter_bound():
    target = json.loads((ROOT / 'decomp/mods/targets/xt4-212.json').read_text())
    declared = mod_target.declared_target_fields('xt4-212')
    assert declared['setp_property_limit'] == target['setp_property_limit'] == '0x79c'


def test_the_xt4_getter_dispatches_through_0x79b():
    """The X-T4 2.12: ids 0xe..0x79b reach the jump table."""
    from tools.bringup.locators.firmware_image import FirmwareImage
    try:
        image = FirmwareImage('xt4-212')
        words = struct.unpack('<16I', image.read(XT4_GETTER, 16 * 4))
    except (OSError, ValueError, KeyError) as error:
        pytest.skip(f'xt4-212 firmware image unavailable: {error}')
    # The X-T4's bound needs its own word: sub r3, r0, #0xe; movw r2, #N; cmp r3, r2; ldrls pc, ...
    at = words.index(SUB_R3_R0_0XE)
    movw, cmp, jump = words[at + 1:at + 4]
    assert (movw & 0xFFF0F000, cmp, jump) == (0xE3002000, 0xE1530002, LDRLS_PC_JUMP)
    bound = (movw >> 4) & 0xF000 | movw & 0xFFF
    target = json.loads((ROOT / 'decomp/mods/targets/xt4-212.json').read_text())
    assert int(target['setp_property_limit'], 16) == 0xE + bound + 1
