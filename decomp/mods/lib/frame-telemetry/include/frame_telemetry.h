#ifndef FRAME_TELEMETRY_H
#define FRAME_TELEMETRY_H

#define FRAME_INPUT_CAPACITY 256u
struct frame_clock_sample {
    unsigned int tick, count, reload, control;
    int direction, status;
};
enum frame_input_kind { FRAME_INPUT_KEY = 1, FRAME_INPUT_TOUCH, FRAME_INPUT_COMMAND };
struct frame_input_record {
    unsigned int sequence, received, source_ms, kind, code, phase, x, y;
    struct frame_clock_sample clock;
};
struct frame_input_ring {
    unsigned int written, overwritten;
    unsigned int lock, dropped;
    struct frame_input_record records[FRAME_INPUT_CAPACITY];
};
enum frame_phase {
    FRAME_INPUT, FRAME_MODEL, FRAME_LAYOUT_START, FRAME_LAYOUT_END,
    FRAME_BUILD_START, FRAME_BUILD_END, FRAME_SUBMIT, FRAME_GPU_DONE,
    FRAME_EXPORT_DONE, FRAME_PRESENT, FRAME_GPU_IRQ, FRAME_PHASE_COUNT
};
enum frame_record_flags {
    FRAME_RETAINED_LAYOUT = 1u,
    /* `drawn_timestamp` and `resolved_timestamp` hold this frame's export. */
    FRAME_EXPORT_SPLIT = 2u,
    FRAME_PREWARMED = 4u,
    FRAME_CLOCK_ERROR = 8u,
    /* Frames shown after the view was hidden and before any input: an
     * opening, whose cold cost is budgeted as a visit, not as dropped frames. */
    FRAME_OPENING = 16u,
    /* Includes the frame reaching the spring's target; excludes preparation
     * at the starting position and later screen cleanup. */
    FRAME_TRANSITION = 32u,
    FRAME_VECTOR_RASTERIZED = 64u,
    FRAME_PRESENTED_ASSETS_PENDING = 128u,
    /* Bits 8-15 count the list row cells the frame's layout laid out, and
     * bits 16-23 the rows its window held; each saturates at 255. */
    FRAME_CELLS_SHIFT = 8u, FRAME_WINDOW_ROWS_SHIFT = 16u,
    FRAME_COUNT_MASK = 0xffu
};
struct frame_record {
    unsigned int sequence, valid, tag, flags;
    unsigned int stamps[FRAME_PHASE_COUNT];
    struct frame_clock_sample clocks[FRAME_PHASE_COUNT];
    unsigned int boundary_start, boundary_present, missed_vblanks;
    unsigned int draw_calls, filled_pixels, blended_pixels, texture_bytes, glyph_bytes;
    unsigned int irq_count, irq_status, command_words;
    unsigned int output_callback_timestamp, output_callback_interval;
    unsigned int input_sequence;
    struct frame_clock_sample output_clock;
    /* Toolkit work since the previous record: layer passes, linear lookup
     * slots visited and refreshes held for arriving glyphs or icons. */
    unsigned int layer_passes, table_slots, held_frames;
    /* Between SUBMIT and GPU_DONE: drawing finished, then the alpha
     * conversion finished. Only frames that convert alpha have them. */
    unsigned int drawn_timestamp, resolved_timestamp;
};
/* The caller owns `records`: `capacity` records of storage, sized for its build. */
struct frame_telemetry {
    unsigned int abi, capacity, record_bytes, clock_hz;
    volatile unsigned int written, boundaries, frozen, overwritten;
    volatile unsigned int published;
    struct frame_record *records;
};
void frame_telemetry_init(struct frame_telemetry *ring, struct frame_record *records,
                          unsigned int capacity, unsigned int clock_hz);
struct frame_record *frame_telemetry_record(struct frame_telemetry *ring, unsigned int sequence);
unsigned int frame_telemetry_begin(struct frame_telemetry *ring, unsigned int tag);
void frame_telemetry_stamp(struct frame_telemetry *ring, unsigned int sequence,
                           enum frame_phase phase, unsigned int timestamp);
void frame_telemetry_boundary(struct frame_telemetry *ring);
unsigned int frame_input_record(struct frame_input_ring *ring, unsigned int received,
    unsigned int source_ms, unsigned int kind, unsigned int code,
    unsigned int phase, unsigned int x, unsigned int y,
    const struct frame_clock_sample *clock);
#endif
