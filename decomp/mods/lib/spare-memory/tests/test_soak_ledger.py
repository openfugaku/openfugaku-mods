"""The memory soak's ledger reader: free bytes as provider.c `gaps` counts them, and a refusal, never a silent
skip, for a renamed table or an unknown layout (the soak read a removed `spare` table and passed without free
bytes, 2026-12-22)."""
import importlib

import pytest

ledger = importlib.import_module('decomp.mods.lib.spare-memory.walkthroughs.spare_ledger')

# X-E2S 1.11's ranges; the spill region inside the first, as an SD image links it.
RANGES = [(0x1f60000, 0x2000000), (0x2488000, 0x2568000), (0, 0)]
REGION, SPILL = (0x390000, 0x5e0c68), (0x1f60000, 0x1fffed4)
SPILL_TABLE = 0x503500
SYMBOLS = {
    ledger.RANGES: (0x503444, 3 * 8),
    ledger.LEASES: (0x405a81c4, 16 * 8),
    '__x70mod_region_start': (REGION[0], 0), '__x70mod_region_end': (REGION[1], 0),
    ledger.SPILLS[0]: (SPILL_TABLE, 0), ledger.SPILLS[1]: (SPILL_TABLE + 8, 0),
    ledger.PLACES[0]: (0x405e11d8, 0), ledger.PLACES[1]: (0x405e11d8 + 3 * 12, 0),
    ledger.FAULTS: (0x405a7e78, 16),
}


def memory(ranges, leases, places=(), faults=(), spills=(SPILL,)):
    words = {SYMBOLS[ledger.FAULTS][0] + 4 * i: word for i, word in enumerate(faults)}
    words.update({SYMBOLS[ledger.PLACES[0]][0] + 4 * i: word for i, word in enumerate(sum(places, ()))})
    for base, rows in ((SPILL_TABLE, spills), (SYMBOLS[ledger.RANGES][0], ranges), (SYMBOLS[ledger.LEASES][0], leases)):
        for i, (start, end) in enumerate(rows):
            words[base + 8 * i], words[base + 8 * i + 4] = start, end
    return lambda address: words.get(address, 0)


def test_free_bytes_skip_the_spill_and_every_held_lease():
    leases = [(0x2488000, 0x2489000), (0, 0), (0x2500000, 0x2510000)]
    row = ledger.read(memory(RANGES, leases), SYMBOLS)
    tail = 0x2000000 - SPILL[1]
    gaps = [tail, 0x2500000 - 0x2489000, 0x2568000 - 0x2510000]
    assert row['free'] == sum(gaps)
    assert row['largest'] == max(gaps)
    assert row['leases'] == [dict(start='0x2488000', bytes=0x1000), dict(start='0x2500000', bytes=0x10000)]


def test_a_lease_that_covers_a_range_end_leaves_no_gap_after_it():
    row = ledger.read(memory(RANGES, [(0x2560000, 0x2568000)]), SYMBOLS)
    assert row['free'] == (0x2000000 - SPILL[1]) + (0x2560000 - 0x2488000)


def test_a_planned_buffer_is_taken_only_while_it_is_held():
    places = [(0x2488000, 0x2498000, 1), (0x2498000, 0x24a8000, 0), (0, 0, 1)]
    row = ledger.read(memory(RANGES, [(0x2560000, 0x2568000)], places), SYMBOLS)
    assert row['free'] == (0x2000000 - SPILL[1]) + (0x2560000 - 0x2498000)
    assert row['largest'] == 0x2560000 - 0x2498000
    assert row['leases'] == [dict(start='0x2488000', bytes=0x10000), dict(start='0x2560000', bytes=0x8000)]


def test_planned_buffers_that_share_bytes_count_once():
    places = [(0x2488000, 0x2498000, 1), (0x2490000, 0x24a0000, 1)]
    row = ledger.read(memory(RANGES, [], places), SYMBOLS)
    assert row['free'] == (0x2000000 - SPILL[1]) + (0x2568000 - 0x24a0000)


def test_every_spill_window_is_taken_when_a_later_one_lies_below_the_first():
    spills = [(0x2488000, 0x42538000), (0x1f60000, 0x1f70000)]
    symbols = dict(SYMBOLS, **{ledger.SPILLS[1]: (SPILL_TABLE + 16, 0)})
    row = ledger.read(memory(RANGES, [], spills=spills), symbols)
    assert row['free'] == (0x2000000 - 0x1f70000) + (0x2568000 - 0x2538000)


def test_a_spill_table_of_another_shape_fails():
    symbols = dict(SYMBOLS, **{ledger.SPILLS[1]: (SPILL_TABLE + 12, 0)})
    with pytest.raises(ledger.LedgerError, match='start/end pairs'):
        ledger.read(memory(RANGES, []), symbols)


def test_a_places_table_of_another_shape_fails():
    symbols = dict(SYMBOLS, **{ledger.PLACES[1]: (SYMBOLS[ledger.PLACES[0]][0] + 16, 0)})
    with pytest.raises(ledger.LedgerError, match='planned places'):
        ledger.read(memory(RANGES, []), symbols)


def test_a_refused_planned_borrow_is_reported():
    assert ledger.plan_faults(memory(RANGES, []), SYMBOLS) is None
    assert ledger.plan_faults(memory(RANGES, [], faults=(1, 2, 3, 4)), SYMBOLS) == [1, 2, 3, 4]


@pytest.mark.parametrize('name', [ledger.LEASES, ledger.RANGES, ledger.SPILLS[1], *ledger.PLACES, ledger.FAULTS])
def test_a_missing_symbol_fails(name):
    symbols = {key: value for key, value in SYMBOLS.items() if key != name}
    with pytest.raises(ledger.LedgerError, match=name):
        ledger.read(memory(RANGES, []), symbols)


def test_the_removed_spare_table_alone_fails():
    """The old reader's input: provider.c's local `spare` and `ranges`, and no global tables."""
    old = {'spare': (0x405a81c4, 128), 'ranges': (0x503444, 24),
           **{key: value for key, value in SYMBOLS.items() if key.startswith('__')}}
    with pytest.raises(ledger.LedgerError, match='missing'):
        ledger.read(memory(RANGES, []), old)


def test_a_table_that_is_not_pairs_fails():
    symbols = dict(SYMBOLS, **{ledger.LEASES: (SYMBOLS[ledger.LEASES][0], 100)})
    with pytest.raises(ledger.LedgerError, match='pairs'):
        ledger.read(memory(RANGES, []), symbols)


def test_a_lease_outside_the_ranges_means_an_unknown_layout():
    """Entries of three words (start, end, flags) read as pairs put a flags word where a start belongs."""
    with pytest.raises(ledger.LedgerError, match='layout'):
        ledger.read(memory(RANGES, [(0x2488000, 0x2489000), (1, 0x2500000)]), SYMBOLS)
