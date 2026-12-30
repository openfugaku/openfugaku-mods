#include "frame_telemetry.h"
#include <assert.h>
#define RING_CAPACITY 8u
static struct frame_telemetry ring;
static struct frame_record records[RING_CAPACITY];
static struct frame_input_ring inputs;
int main(void)
{
    struct frame_clock_sample clock;
    unsigned int i, sequence;
    frame_telemetry_init(&ring, records, RING_CAPACITY, 3000000u);
    sequence = frame_telemetry_begin(&ring, 4);
    frame_telemetry_stamp(&ring, sequence, FRAME_INPUT, 0xfffffff0u);
    for (i = 0; i < 4; ++i) frame_telemetry_boundary(&ring);
    frame_telemetry_stamp(&ring, sequence, FRAME_PRESENT, 0x10u);
    assert(ring.records[0].missed_vblanks == 3);
    assert(ring.records[0].stamps[FRAME_PRESENT] - ring.records[0].stamps[FRAME_INPUT] == 32u);
    assert(ring.records[0].valid == ((1u << FRAME_INPUT) | (1u << FRAME_PRESENT)));
    assert(ring.published == 1);
    frame_telemetry_stamp(&ring, sequence, FRAME_PRESENT, 0x10u);
    assert(ring.published == 1);
    assert(frame_input_record(&inputs, 123, 1, FRAME_INPUT_TOUCH, 0, 2, 350, 180, 0) == 1);
    assert(inputs.records[0].received == 123 && inputs.records[0].y == 180);
    assert(inputs.records[0].clock.tick == 0 && inputs.records[0].clock.status == 0);
    clock = (struct frame_clock_sample){1000u, 2000u, 30000u, 0x23u, -1, -4};
    assert(frame_input_record(&inputs, 125, 1, FRAME_INPUT_KEY, 0, 4, 1, 2, &clock) == 2);
    assert(inputs.records[1].clock.tick == 1000u && inputs.records[1].clock.count == 2000u);
    assert(inputs.records[1].clock.reload == 30000u && inputs.records[1].clock.control == 0x23u);
    assert(inputs.records[1].clock.direction == -1 && inputs.records[1].clock.status == -4);
    inputs.lock = 1;
    assert(frame_input_record(&inputs, 124, 1, FRAME_INPUT_TOUCH, 0, 3, 350, 180, 0) == 0);
    assert(inputs.dropped == 1 && inputs.written == 2);
    for (i = 0; i < RING_CAPACITY; ++i) frame_telemetry_begin(&ring, 2);
    assert(ring.overwritten == 1);
    frame_telemetry_stamp(&ring, sequence, FRAME_MODEL, 123);
    assert(ring.records[0].valid == 0); /* A stale writer cannot corrupt a reused slot. */
    assert(ring.records[0].flags == 0);
    ring.frozen = 1;
    assert(frame_telemetry_begin(&ring, 0) == 0);
    frame_telemetry_stamp(&ring, ring.written, FRAME_PRESENT, 123);
    frame_telemetry_boundary(&ring);
    assert(ring.boundaries == 4 && ring.records[0].valid == 0);
    frame_telemetry_init(&ring, records, RING_CAPACITY, 3000000u);
    assert(ring.published == 1 && ring.written == 0);
    assert(__builtin_offsetof(struct frame_telemetry, published) == 32);
    assert(ring.records == records && ring.capacity == RING_CAPACITY);
    assert(frame_telemetry_record(&ring, 0) == 0);
    assert(frame_telemetry_record(&ring, RING_CAPACITY + 1) == &records[0]);
    assert(sizeof(struct frame_record) == 424);
    assert(sizeof(struct frame_input_record) == 56);
    return 0;
}
