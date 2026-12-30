"""internal-data-backup on the X-S10 3.11: the target's backup defines match its located flash facts."""
import json
from pathlib import Path

from tools import stock_facts

ROOT = Path(__file__).resolve().parents[4]
TARGET = json.loads((ROOT / 'decomp/mods/targets/xs10-311.json').read_text())


def test_the_backup_window_is_the_located_flash_window():
    facts = json.loads(stock_facts.target_file(TARGET, 'symbol_map').read_text())['facts']
    window = facts['flash']['value']['window']
    defines = TARGET['defines']
    assert int(defines['FM_INTERNAL_STORAGE_BASE'], 0) == int(window['address'], 0)
    assert int(defines['FM_INTERNAL_STORAGE_BYTES'], 0) == int(window['size'], 0)
    # backup.c reads every block through the target's flash_read_wait, the wrapper the
    # standalone NOR backup read the camera's blocks through.
    assert int(TARGET['symbols']['flash_read_wait'], 0) == 0x011d3f0c


def test_no_request_can_end_at_the_window_s_end():
    # The reader core 0x011d3c08 compares address + length with -0xc000001 and refuses what is above (-30).
    defines = TARGET['defines']
    base, size, tail = (int(defines[name], 0) for name in (
        'FM_INTERNAL_STORAGE_BASE', 'FM_INTERNAL_STORAGE_BYTES', 'FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES'))
    last_accepted_end = 0x100000000 - 0xc000001
    assert base + size - tail <= last_accepted_end < base + size
    assert tail == 0x10000      # a whole 64 KiB block: no request starts inside the last one either


def test_the_prefix_fills_the_fixed_name_offsets():
    # backup.c builds PREFIX "_NNN.IMG" with fixed offsets: four characters.
    assert len(TARGET['defines']['FM_INTERNAL_BACKUP_PREFIX']['text']) == 4


def test_the_block_is_leased_from_spare_memory_that_fits_it():
    # block_lease.c leases FM_BACKUP_BLOCK_BYTES (128 KiB) cached from lib/spare-memory (memory/xp4 on this body).
    entry = json.loads((ROOT / 'decomp/mods/internal-data-backup/mod.json').read_text())['xp4_targets']['xs10-311']
    assert 'xpp/block_lease.c' in entry['sources'] and 'xpp/block_heap.c' not in entry['sources']
    assert 'spare-memory' in entry['libs']
    ranges = [int(value, 0) for value in TARGET['spare_memory_ranges']]
    spans = list(zip(ranges[::2], ranges[1::2]))
    assert any(end - start >= 128 * 1024 for start, end in spans)
    # Clear of the NOR backup page and buffer and the camera-code arena.
    assert all(end <= 0x00f84000 or start >= 0x00fa0000 for start, end in spans)
