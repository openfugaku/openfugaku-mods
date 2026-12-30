#include "frame_telemetry.h"
#include <string.h>

void frame_telemetry_init(struct frame_telemetry *ring, struct frame_record *records,
                          unsigned int capacity, unsigned int clock_hz)
{
    /* Keep the publication word monotonic even while resetting a capture.
     * Caller-owned storage starts zeroed; observers never see a false reset. */
    memset(ring, 0, __builtin_offsetof(struct frame_telemetry, published));
    memset(records, 0, capacity * sizeof *records);
    ring->abi = 6;
    ring->capacity = capacity;
    ring->record_bytes = sizeof *records;
    ring->clock_hz = clock_hz;
    ring->records = records;
}

struct frame_record *frame_telemetry_record(struct frame_telemetry *ring, unsigned int sequence)
{
    if (!sequence || !ring->capacity) return 0;
    return &ring->records[(sequence - 1u) % ring->capacity];
}

unsigned int frame_telemetry_begin(struct frame_telemetry *ring, unsigned int tag)
{
    unsigned int sequence;
    struct frame_record *record;
    if (ring->frozen || !ring->capacity) return 0;
    sequence = ring->written + 1u;
    record = frame_telemetry_record(ring, sequence);
    *record = (struct frame_record){.sequence = sequence, .tag = tag,
                                  .boundary_start = ring->boundaries};
    __sync_synchronize();
    ring->written = sequence;
    if (sequence > ring->capacity) ++ring->overwritten;
    return sequence;
}

void frame_telemetry_stamp(struct frame_telemetry *ring, unsigned int sequence,
                           enum frame_phase phase, unsigned int timestamp)
{
    struct frame_record *record;
    if (ring->frozen || phase >= FRAME_PHASE_COUNT) return;
    record = frame_telemetry_record(ring, sequence);
    if (!record || record->sequence != sequence) return;
    record->stamps[phase] = timestamp;
    if (phase == FRAME_PRESENT) {
        unsigned int elapsed = ring->boundaries - record->boundary_start;
        record->boundary_present = ring->boundaries;
        record->missed_vblanks = elapsed ? elapsed - 1u : 0;
    }
    __sync_synchronize();
    if (!(__sync_fetch_and_or(&record->valid, 1u << phase) & (1u << phase)) && phase == FRAME_PRESENT)
        ++ring->published;
}

void frame_telemetry_boundary(struct frame_telemetry *ring)
{
    if (!ring->frozen) ++ring->boundaries;
}

unsigned int frame_input_record(struct frame_input_ring *ring, unsigned int received,
    unsigned int source_ms, unsigned int kind, unsigned int code,
    unsigned int phase, unsigned int x, unsigned int y,
    const struct frame_clock_sample *clock)
{
    unsigned int sequence;
    if (__sync_lock_test_and_set(&ring->lock, 1)) {
        __sync_fetch_and_add(&ring->dropped, 1);
        return 0;
    }
    sequence = ring->written + 1u;
    ring->records[(sequence - 1u) % FRAME_INPUT_CAPACITY] =
        (struct frame_input_record){sequence, received, source_ms, kind, code, phase, x, y,
            clock ? *clock : (struct frame_clock_sample){0}};
    __sync_synchronize();
    ring->written = sequence;
    if (sequence > FRAME_INPUT_CAPACITY) ++ring->overwritten;
    __sync_lock_release(&ring->lock);
    return sequence;
}
