"""Static evidence for X-T4 2.12 still-passes begin-compression symbols."""
import json
from pathlib import Path
import struct

import pytest

from tools import firmware_registry as registry
from tools.bringup.locators.corpus import Corpus
from tools import firmware_registry, stock_facts

ROOT = Path(__file__).resolve().parents[5]
ADDRESSES = stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'mod-stock-addresses.json')
FACTS = stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'facts.json')


def _overlay_corpus(fw_id, unit):
    try:
        return Corpus(fw_id, unit=unit)
    except (registry.RegistryError, FileNotFoundError, ValueError) as error:
        pytest.skip(f'{fw_id} {unit} bytes are not materialized: {error}')


def _normalize_arm_words(words):
    """Mask out PC-relative B/BL displacements for cross-body comparison."""
    out = []
    for word in words:
        if (word & 0xfe000000) == 0xea000000:
            out.append(word & 0xff000000)
        else:
            out.append(word)
    return out


def test_xt4_still_begin_slot_and_metadata_begin_compression_match_xt3():
    addresses = json.loads(ADDRESSES.read_text())['addresses']
    slot = int(addresses['xpp_still_begin_slot'], 0)
    begin = int(addresses['metadata_begin_compression'], 0)
    assert slot == 0x0401c424
    assert begin == 0x0401a204

    facts = json.loads(FACTS.read_text())['facts']
    assert facts['mod_symbols']['value']['symbols']['xpp_still_begin_slot']['address'] == slot
    assert facts['mod_symbols']['value']['symbols']['metadata_begin_compression']['address'] == begin

    xt4 = _overlay_corpus('xt4-212', 'stream-00ae0274')
    slot_target = struct.unpack('<I', xt4.read(slot, 4))[0]
    assert slot_target == begin

    # 80-instruction body from push {r4..r8,sb,fp,lr} through the final branch back to the epilogue.
    xt4_words = struct.unpack('<80I', xt4.read(begin, 80 * 4))
    assert xt4_words[0] == 0xe92d4bf0   # push {r4, r5, r6, r7, r8, sb, fp, lr}
    # XPP_JPEG_CAPACITY_OFFSET = 0xc8, XPP_JPEG_BOUND_OFFSET = 0xcc
    assert xt4_words[18] == 0xe58430c8  # str r3, [r4, #0xc8] @ 0x0401a24c
    assert xt4_words[20] == 0xe58430cc  # str r3, [r4, #0xcc] @ 0x0401a254
    assert xt4_words[56] == 0xe58430c8  # str r3, [r4, #0xc8] @ 0x0401a2e4
    assert xt4_words[66] == 0xe58430cc  # str r3, [r4, #0xcc] @ 0x0401a30c
    assert xt4_words[78] == 0xe58430cc  # str r3, [r4, #0xcc] @ 0x0401a33c

    xt3 = _overlay_corpus('xt3-511', 'overlay-arena')
    xt3_begin = struct.unpack('<I', xt3.read(0x0395145c, 4))[0]
    assert xt3_begin == 0x0394e81c
    xt3_words = struct.unpack('<80I', xt3.read(xt3_begin, 80 * 4))
    assert _normalize_arm_words(xt4_words) == _normalize_arm_words(xt3_words)
