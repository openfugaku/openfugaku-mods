"""Decode the mod frame/input ABI without opening a camera or running firmware."""
import struct

from tools.hardware_trace.clock import COUNTS_PER_MS, counts

PHASES = ('input', 'model', 'layout_start', 'layout_end', 'build_start',
          'build_end', 'submit', 'gpu_done', 'export_done', 'present', 'gpu_irq')

PAIRS = {'input_to_model': (0, 1), 'model_to_layout': (1, 2),
         'clay_layout': (2, 3), 'layout_to_build': (3, 4),
         'draw_list_build': (4, 5), 'gl_driver': (5, 6),
         'gpu_finish_wait': (6, 7), 'pixel_export': (7, 8),
         'output_wait': (8, 9), 'input_to_present': (0, 9),
         'gpu_submit_to_irq': (6, 10)}

# The records pointer is a guest address; the host reads records from their own symbol.
HEADER = struct.Struct('<10I')
ABI = 6
METADATA_WORD = 4 + 7 * len(PHASES)
RECORD = struct.Struct('<' + 'I' * (METADATA_WORD + 14 + 6 + 3 + 2))
INPUT = struct.Struct('<14I')
FRAME_EXPORT_SPLIT = 2  # The record has both of the export's inner stamps.
FRAME_CLOCK_ERROR = 8  # Mirrors frame_telemetry.h; a stamp's clock read failed.
FRAME_OPENING = 16  # Shown after the view was hidden, before any input.
FRAME_PRESENTED_ASSETS_PENDING = 128  # Presented with images or glyphs still to come.
# The kernel reports milliseconds, advancing by ten at each timer reload.
CLOCK_COUNTS_PER_TICK = COUNTS_PER_MS
# The composition of the first ABI-3 camera run, which assumed one tick per reload period.
PREVIOUS_COUNTS_PER_TICK = 30000


def decode_clock(values):
    clock = dict(zip(('tick', 'count', 'reload', 'control', 'direction', 'status'), values))
    for name in ('direction', 'status'):
        clock[name] = (clock[name] + 0x80000000) % 0x100000000 - 0x80000000
    return clock


def clock_counts(clock, counts_per_tick=CLOCK_COUNTS_PER_TICK):
    """Unwrapped timer counts timer_clock.c composes from one raw clock sample."""
    return counts(clock['tick'], clock['count'], up=clock['direction'] > 0,
                  counts_per_tick=counts_per_tick, reload=clock['reload'])


def checked_clock(clock, stamp):
    if clock['status'] or clock['direction'] not in (-1, 1):
        raise ValueError('invalid clock sample')
    value = clock_counts(clock)
    if value & 0xffffffff != stamp:
        raise ValueError('timestamp disagrees with its clock sample')
    return value


def clock_timestamp(clock, counts_per_tick=CLOCK_COUNTS_PER_TICK):
    """The 32-bit timestamp stored in the ring for one raw clock sample."""
    return clock_counts(clock, counts_per_tick) & 0xffffffff


def decode_input(raw):
    values = INPUT.unpack(raw)
    result = dict(zip(('sequence', 'received', 'source_ms', 'kind', 'code', 'phase', 'x', 'y'), values[:8]))
    result['clock'] = decode_clock(values[8:])
    return result

def decode_record(raw):
    values = RECORD.unpack(raw)
    result = dict(zip(('sequence', 'valid', 'tag', 'flags'), values[:4]))
    result['stamps'] = values[4:4 + len(PHASES)]
    position = 4 + len(PHASES)
    result['clocks'] = [decode_clock(values[position + i * 6:position + (i + 1) * 6])
                        for i in range(len(PHASES))]
    position += 6 * len(PHASES)
    result.update(zip(('boundary_start', 'boundary_present', 'missed_vblanks',
                       'draw_calls', 'filled_pixels', 'blended_pixels', 'texture_bytes',
                       'glyph_bytes', 'irq_count', 'irq_status', 'command_words',
                       'output_callback_timestamp', 'output_callback_interval', 'input_sequence'),
                      values[position:position + 14]))
    result['output_clock'] = decode_clock(values[position + 14:position + 20])
    result.update(zip(('layer_passes', 'table_slots', 'held_frames',
                       'drawn_timestamp', 'resolved_timestamp'), values[position + 20:]))
    return result

def decode(raw):
    """Decode a header followed by its records, as read from the header and records symbols."""
    abi, capacity, size, hz, written, boundaries, frozen, overwritten, published, _records = HEADER.unpack_from(raw)
    if abi != ABI or size != RECORD.size or not capacity or not hz:
        raise ValueError(f'Unsupported frame ring {(abi, capacity, size, hz)}')
    if len(raw) != HEADER.size + capacity * size:
        raise ValueError('Truncated frame ring')
    if not frozen:
        raise ValueError('Ring must be frozen before USB readout')
    records = []
    for seq in range(max(1, written - capacity + 1), written + 1):
        offset = HEADER.size + (seq - 1) % capacity * size
        item = decode_record(raw[offset:offset + size])
        if item['sequence'] != seq:
            raise ValueError('Ring sequence mismatch')
        records.append(item)
    return dict(abi=abi, clock_hz=hz, written=written, boundaries=boundaries,
                overwritten=overwritten, published=published, records=records)

def delta(a, b):
    return (b - a) & 0xffffffff


# Builds that publish a frame when its copy returns stamp export_done before
# GPU_DONE; earlier builds stamped them the other way round. The pair is the
# CPU step between the two, whichever comes first. The copy-completion
# interrupt can also publish (stamp present) before the rendering task stamps
# export_done: seen on a camera, 207 ticks earlier.
UNORDERED_PAIRS = frozenset({'pixel_export', 'output_wait'})


def pair_phases(name, stamps):
    """The (start, end) phase indexes of pair `name` in one record's order."""
    a, b = PAIRS[name]
    if name in UNORDERED_PAIRS and delta(stamps[b], stamps[a]) < delta(stamps[a], stamps[b]):
        return b, a
    return a, b


def pair_ticks(name, stamps):
    """Ticks of phase pair `name` in one record's stamps."""
    a, b = pair_phases(name, stamps)
    return delta(stamps[a], stamps[b])


def export_split_ticks(record):
    """The three parts of `gpu_finish_wait` for a frame that converts alpha:
    waiting for drawing, the CPU's alpha conversion, and the scanout copy.
    None for a frame without the stamps (opaque frames convert nothing)."""
    if not record['flags'] & FRAME_EXPORT_SPLIT:
        return None
    submit, done = (record['stamps'][PHASES.index(name)] for name in ('submit', 'gpu_done'))
    drawn, resolved = record['drawn_timestamp'], record['resolved_timestamp']
    parts = dict(drawing=delta(submit, drawn), conversion=delta(drawn, resolved),
                 copy=delta(resolved, done))
    if sum(parts.values()) != delta(submit, done):
        raise ValueError('export stamps are out of order')
    return parts
