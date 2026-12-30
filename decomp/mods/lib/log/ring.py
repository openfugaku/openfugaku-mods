"""Read the FujiMod event log out of a running body's RAM.

`FM_Log_state` is a pointer to one session block that the first record places:
a 16-byte header (`struct FM_LogState`: lock, next_sequence, count, capacity)
followed by `capacity` 40-byte records in slot order. A reader resolves the
pointer, reads the header for the capacity, reads the whole block and sorts the
records by sequence. Reads are the caller's; this module only checks and decodes
the bytes, so it serves every body and transport.
"""
from hashlib import sha256
import struct

from decomp.mods.lib.log import decode

SYMBOL = 'FM_Log_state'
HEADER = struct.Struct('<4I')
RECORD = decode.RECORD


def pointer(symbols):
    """(address, width) of the FM_Log_state pointer in a link manifest's symbols, or None."""
    row = next((s for s in symbols if s.get('name') == SYMBOL), None)
    if row is None:
        return None
    address, width = int(str(row.get('address', 0)), 0), int(str(row.get('size', 0)), 0)
    if row.get('type') != 'STT_OBJECT' or width not in (4, 8) or address % width:
        raise ValueError(f'{SYMBOL} must be an aligned 32- or 64-bit pointer object')
    return address, width


def block_bytes(header):
    """The session block's size from its header bytes."""
    _, _, count, capacity = HEADER.unpack_from(header)
    if not capacity or count > capacity:
        raise ValueError(f'{SYMBOL} block header is not an initialized ring: count {count}, capacity {capacity}')
    return HEADER.size + capacity * RECORD.size


def chronological(raw):
    """The block's used records in sequence order."""
    capacity = (len(raw) - HEADER.size) // RECORD.size
    rows = sorted((RECORD.unpack_from(raw, HEADER.size + index * RECORD.size) for index in range(capacity)),
                  key=lambda row: row[0])
    return b''.join(RECORD.pack(*row) for row in rows if row[0])


def summary(raw, *, address):
    """A receipt entry for one block read at `address`, and its chronological records."""
    if len(raw) != block_bytes(raw):
        raise ValueError(f'{SYMBOL} block read does not match its header capacity')
    lock, next_sequence, count, capacity = HEADER.unpack_from(raw)
    records = chronological(raw)
    lines, events = [], []
    build = decode.Build()
    assembler = decode.TextLines()
    try:
        for item in build.records(records):
            if item['event'] == 'Log_Text':
                lines.extend(assembler.add(item))
            else:
                events.append(item)
        lines.extend(assembler.flush())
    finally:
        build.close()
    entry = dict(address=hex(address), size=len(raw), capacity=capacity, lock=lock,
                 next_sequence=next_sequence, count=count, records=len(records) // RECORD.size,
                 raw_sha256=sha256(raw).hexdigest(), lines=lines, events=events)
    return entry, records
