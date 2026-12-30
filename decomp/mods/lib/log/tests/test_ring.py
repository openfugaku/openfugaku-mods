"""The event log reader follows FM_Log_state to its session block and sorts the ring."""
import struct

import pytest

from decomp.mods.lib.log import decode, ring


def block(capacity, rows, *, first_slot=0):
    raw = bytearray(ring.HEADER.size + capacity * ring.RECORD.size)
    ring.HEADER.pack_into(raw, 0, 0, len(rows), len(rows), capacity)
    for row in rows:
        slot = (row[0] - 1 + first_slot) % capacity
        ring.RECORD.pack_into(raw, ring.HEADER.size + slot * ring.RECORD.size, *row)
    return bytes(raw)


def test_pointer_symbol_is_an_aligned_pointer_object():
    assert ring.pointer([]) is None
    row = dict(name='FM_Log_state', address='0x20fe00', size=8, type='STT_OBJECT', section='.bss')
    assert ring.pointer([row]) == (0x20fe00, 8)
    assert ring.pointer([dict(row, size=4, address='0x20fe04')]) == (0x20fe04, 4)
    for bad in (dict(row, size=16), dict(row, type='STT_FUNC'), dict(row, address='0x20fe04')):
        with pytest.raises(ValueError, match='FM_Log_state'):
            ring.pointer([bad])


def test_header_gives_the_block_size():
    assert ring.block_bytes(struct.pack('<4I', 0, 3, 3, 960)) == 16 + 960 * 40
    for header in (struct.pack('<4I', 0, 0, 0, 0), struct.pack('<4I', 0, 9, 9, 8)):
        with pytest.raises(ValueError, match='FM_Log_state'):
            ring.block_bytes(header)


def test_summary_sorts_a_wrapped_ring_and_assembles_text():
    events = {name: index for index, (name, _) in enumerate(decode.Build().events)}
    rows = [(1, 100, 0, events['Init_Enter'], 255, 0x200400, 1, 2, 0x200500, 0)]
    text = b'hello'
    w0, w1, w2 = struct.unpack('<3I', text.ljust(12, b'\0'))
    rows.append((2, 101, 0, events['Log_Text'], 255, 7, (len(text) << 8) | (2 << 16), w0, w1, w2))
    raw = block(4, rows, first_slot=3)
    entry, records = ring.summary(raw, address=0x201000)
    assert [ring.RECORD.unpack_from(records, i * 40)[0] for i in range(2)] == [1, 2]
    assert entry['address'] == '0x201000' and entry['capacity'] == 4 and entry['records'] == 2
    assert [e['event'] for e in entry['events']] == ['Init_Enter']
    assert [(line['text'], line['value']) for line in entry['lines']] == [('hello', 7)]
    with pytest.raises(ValueError, match='capacity'):
        ring.summary(raw[:-40], address=0x201000)
