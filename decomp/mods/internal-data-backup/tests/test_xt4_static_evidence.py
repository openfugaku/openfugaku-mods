"""Static evidence for X-T4 2.12 internal-data-backup stock symbols."""
import hashlib
import json
from pathlib import Path
import struct

import pytest

from tools import firmware_registry as registry
from tools.bringup.locators.corpus import Corpus
from tools import firmware_registry, stock_facts

ROOT = Path(__file__).resolve().parents[4]
ADDRESSES = stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'mod-stock-addresses.json')
FLASH = ROOT / 'fujimod/catalog/firmware/xt4/2.12/flash.generated.json'
FACTS = stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'facts.json')
TARGET = json.loads((ROOT / 'decomp/mods/targets/xt4-212.json').read_text())


def _corpus(firmware='xt4-212'):
    try:
        return Corpus(firmware)
    except (registry.RegistryError, FileNotFoundError, ValueError) as error:
        pytest.skip(f'{firmware} mapped bytes are not materialized: {error}')


def _bl_target(pc, word):
    assert (word >> 24) == 0xeb, f'expected BL at {pc:#x}, got {word:#x}'
    rel = word & 0xffffff
    if rel & 0x800000:
        rel -= 0x1000000
    return pc + 8 + rel * 4


def test_xt4_internal_data_backup_symbols_match_image_and_flash_contract():
    corpus = _corpus()
    symbols = json.loads(ADDRESSES.read_text())['addresses']
    flash = json.loads(FLASH.read_text())
    facts = json.loads(FACTS.read_text())['facts']

    frw = int(symbols['flash_read_wait'], 0)
    assert frw == 0x011a6c7c
    frw_bytes = corpus.read(frw, 52)
    # The X-T4 2.12 13-word body, pinned by hash. X-T3 5.11 (0x01075670) and X-T30 2.01 (0x0106f8a4)
    # have the same body; this test does not read those firmwares.
    assert hashlib.sha256(frw_bytes).hexdigest() == (
        '8e5f555bb8259cea941674fe13ad4d48119eb51f26d58a07e05aabfec1f23237'
    )
    reader = next(r for r in flash['code_ranges'] if r['name'] == 'stock flash reader')
    frw_words = struct.unpack('<13I', frw_bytes)
    assert _bl_target(frw + 0x28, frw_words[10]) == reader['address']

    cancel = int(symbols['ui_cancel_timer3'], 0)
    assert cancel == 0x01fa6134
    cancel_words = struct.unpack('<5I', corpus.read(cancel, 20))
    assert cancel_words[0] == 0xe92d4800  # push {fp, lr}
    assert cancel_words[1] == 0xe28db004  # add fp, sp, #4
    assert cancel_words[2] == 0xe3a00003  # mov r0, #3
    # bl 0x01fa4ce8, the unnamed routine that takes the timer index set just above.
    assert _bl_target(cancel + 0x0c, cancel_words[3]) == 0x01fa4ce8
    assert cancel_words[4] == 0xe8bd8800  # pop {fp, pc}

    restart = int(symbols['ui_restart_timer3_from_settings'], 0)
    assert restart == 0x01fa6148
    assert restart == facts['mod_symbols']['value']['symbols']['ui_activity_reset']['address']
    restart_words = struct.unpack('<3I', corpus.read(restart, 12))
    assert restart_words[:2] == (0xe92d4800, 0xe28db004)
    assert _bl_target(restart + 8, restart_words[2]) == cancel

    assert flash['window'] == {'address': 0xf0000000, 'size': 0x04000000}


def test_the_backup_window_is_the_catalog_s_flash_window():
    window, defines = json.loads(FLASH.read_text())['window'], TARGET['defines']
    assert int(defines['FM_INTERNAL_STORAGE_BASE'], 0) == window['address']
    assert int(defines['FM_INTERNAL_STORAGE_BYTES'], 0) == window['size']
    assert defines['FM_INTERNAL_BACKUP_PREFIX'] == {'text': 'XT04'}


def test_stock_s_reader_refuses_a_request_that_ends_at_the_window_s_end():
    core, end_check = 0x011a6978, 0x011a69bc
    words = struct.unpack('<5I', _corpus().read(end_check, 20))
    assert words == (0xe0848006,        # add r8, r4, r6: address + length
                     0xe3780343,        # cmn r8, #0xc000001
                     0x93570001,        # cmpls r7, #1: the mode
                     0x8a0000a0,        # bhi 0x011a6c50
                     0xe3e01000)
    refusal = end_check + 12 + 8 + 4 * 0xa0
    assert struct.unpack('<I', _corpus().read(refusal, 4)) == (0xe3e0001d,)     # mvn r0, #0x1d: -30
    # No call lies between the entry and the check, so nothing has touched the hardware yet.
    before = struct.unpack(f'<{(end_check - core) // 4}I', _corpus().read(core, end_check - core))
    assert not [word for word in before if word >> 24 == 0xeb]
    base, size, tail = (int(TARGET['defines'][name], 0) for name in (
        'FM_INTERNAL_STORAGE_BASE', 'FM_INTERNAL_STORAGE_BYTES', 'FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES'))
    last_accepted_end = 0x100000000 - 0xc000001
    assert base + size - tail <= last_accepted_end < base + size
    assert tail == 0x10000      # a whole 64 KiB block: no request starts inside the last one either


def test_the_reader_is_the_xs10_s_but_for_its_addresses():
    """The X-S10 camera hung at shutdown after a shortened request inside the last 64 KiB; this reader is the same code."""
    size = 772
    here = struct.unpack(f'<{size // 4}I', _corpus().read(0x011a6978, size))
    there = struct.unpack(f'<{size // 4}I', _corpus('xs10-311').read(0x011d3c08, size))
    differs = [(a, b) for a, b in zip(here, there) if a != b]
    # Calls, the driver state's address (movw/movt r3) and the lock's number (mov r0).
    kinds = (0xff000000, 0xeb000000), (0xfff0f000, 0xe3003000), (0xfff0f000, 0xe3403000), (0xffffff00, 0xe3a00000)
    assert differs and all(any(a & mask == b & mask == kind for mask, kind in kinds) for a, b in differs)


def test_the_block_comes_from_the_graphics_pool_not_from_stock_s_heap():
    entry = json.loads((ROOT / 'decomp/mods/internal-data-backup/mod.json').read_text())['xp4_targets']['xt4-212']
    assert 'xpp/block_heap.c' in entry['sources'] and 'xpp/block_lease.c' not in entry['sources']
    # x70_malloc on this body (lib/memory/xp4/pool-heap): 4 KiB and more come from the mods' reservation.
    assert 'memory/xp4/pool-heap' in entry['libs'] and 'memory/xpp/native-heap' not in entry['libs']
    wiring = json.loads((ROOT / 'decomp/mods/targets/wiring/xt4-212.json').read_text())['libs']
    assert wiring['memory/xp4/pool-heap'] == ['memory/xp4/graphics']
    # No spare-memory range is declared for the X-T4, so there is nothing to lease.
    assert 'spare_memory_ranges' not in TARGET
