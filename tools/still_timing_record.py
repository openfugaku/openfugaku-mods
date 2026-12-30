"""lib/still-passes' x70_still_timing record (decomp/mods/lib/still-passes/exr2/include/x70_still_passes.h):
runs, chain and maintenance counts, the run's shape word, each pass's order and its 3 MHz count, then the ring of every
run's chain counts; and x70_still_timing_shots, the same runs' pass times in SHOT_COUNTS units."""
import struct

STILL_PASSES_MAX = 16
RING = 12
SHOT_COUNTS = 1500
TIMER_HZ = 3_000_000
ORDER_OFFSET = 16
COUNTS_OFFSET = ORDER_OFFSET + (2 * STILL_PASSES_MAX + 3 & ~3)
RING_OFFSET = COUNTS_OFFSET + 4 * STILL_PASSES_MAX
RECORD_BYTES = RING_OFFSET + 4 * RING
SHOTS_BYTES = 2 * RING * STILL_PASSES_MAX


def decode(raw, shots=None):
    """The record's words, the passes the last run ran as {order: counts}, and the last runs' chain counts, oldest
    first (at most the ring of the build that wrote the record); with x70_still_timing_shots' bytes, also those runs' passes as {order: counts}."""
    runs, chain, maintenance, shape = struct.unpack_from('<4I', raw)
    order = struct.unpack_from(f'<{STILL_PASSES_MAX}H', raw, ORDER_OFFSET)
    counts = struct.unpack_from(f'<{STILL_PASSES_MAX}I', raw, COUNTS_OFFSET)
    size = (len(raw) - RING_OFFSET) // 4  # the ring of the build that wrote the record
    ring = struct.unpack_from(f'<{size}I', raw, RING_OFFSET)
    passes = 0 if shape == 0xffffffff else shape >> 24
    last = range(max(0, runs - size), runs)
    record = dict(runs=runs, chain=chain, maintenance=maintenance, shape=shape,
                  passes=dict(zip(order[:passes], counts[:passes])), chains=[ring[n % size] for n in last])
    if shots is not None:
        units = struct.unpack_from(f'<{size * STILL_PASSES_MAX}H', shots)
        record['shot_passes'] = [{o: SHOT_COUNTS * units[n % size * STILL_PASSES_MAX + i]
                                  for i, o in enumerate(order[:passes])} for n in last]
    return record


def read(camera):
    """The record from a walkthrough camera, or None when the build does not link lib/still-passes."""
    if 'x70_still_timing' not in camera.symbols:
        return None
    words = lambda base, size: b''.join(struct.pack('<I', camera.word(base + 4 * i)) for i in range(size // 4))
    shots = camera.symbols.get('x70_still_timing_shots')
    return decode(words(camera.symbols['x70_still_timing'], RECORD_BYTES),
                  None if shots is None else words(shots, SHOTS_BYTES))
