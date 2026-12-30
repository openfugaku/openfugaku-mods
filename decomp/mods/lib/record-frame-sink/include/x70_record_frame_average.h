#ifndef X70_RECORD_FRAME_AVERAGE_H
#define X70_RECORD_FRAME_AVERAGE_H
#include "x70_record_frame_sink.h"
#include "x70_record_image_merge.h"

enum x70_record_frame_finish_action {
    X70_RECORD_FRAME_CONTINUE = 0,
    X70_RECORD_FRAME_INCLUDE_LAST = 1,
    X70_RECORD_FRAME_SAVE_PREFIX = 2
};
/* The recording owner identifies the closing input from its acquisition
 * policy. INCLUDE_LAST appends it before finalizing; SAVE_PREFIX uses its
 * raster only as the output container and finalizes the earlier prefix into
 * it. This callback is not itself a capture timer. */
typedef int (*x70_record_frame_finish)(void *, const struct x70_record_frame_event *);
/* Existing native registration can be supplied directly. -61 rejects a frame
 * without extending acquisition; other failures stop the stream. A callback
 * must complete/drain all native work before returning to this adapter. */
typedef int (*x70_record_frame_append)(void *, struct x70_image_average *,
    const struct x70_image_plane *, const struct x70_image_plane *);

struct x70_record_frame_average {
    struct x70_record_frame_sink sink;
    struct x70_image_average average;
    struct x70_image_plane reference;
    x70_record_frame_finish finish;
    void *context;
    x70_record_frame_append append;
    unsigned int active, sequence, received, accepted, finalized, disposition;
    int status;
    unsigned int cancelled;
};

/* All planes are caller-owned leases. reference receives a copy of the first
 * developed input and remains immutable. Reserve the entire working set
 * before starting the producer. This API neither allocates camera memory nor
 * changes the producer, exposure settings, shutter timing or drive mode. */
int x70_record_frame_average_begin(struct x70_record_frame_average *,
    const struct x70_image_plane *reference, const struct x70_image_plane *buffers,
    unsigned int buffer_count, unsigned int capacity, x70_record_frame_finish,
    void *context, x70_record_frame_append);
/* Stop accepting developed rasters while the native producer drains. Future
 * developed events remain CONSUMED, so they cannot append or reach storage.
 * Cancellation is serialized with event delivery and is rejected after the
 * prefix has been finalized. */
int x70_record_frame_average_cancel(struct x70_record_frame_average *);
/* Producer, processing, registration and storage must have drained first.
 * On error retain leases until that drain is established, including any
 * registration engine's retained report. */
int x70_record_frame_average_end(struct x70_record_frame_average *);
#endif
