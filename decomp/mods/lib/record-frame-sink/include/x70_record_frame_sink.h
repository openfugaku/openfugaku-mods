#ifndef X70_RECORD_FRAME_SINK_H
#define X70_RECORD_FRAME_SINK_H

struct stage_state;
struct record_image_description;

enum x70_record_frame_disposition {
    X70_RECORD_FRAME_SAVE = 0,
    X70_RECORD_FRAME_CONSUMED = 1
};
enum x70_record_frame_event_kind {
    X70_RECORD_FRAME_ENCODE,
    X70_RECORD_FRAME_DEVELOPED
};
struct x70_record_frame_event {
    struct stage_state *stage;
    const struct record_image_description *image;
    int mode, source, direct;
    unsigned int sequence, kind;
};
/* Called synchronously in the original processing task, before each native
 * compression operation. All image descriptors are borrowed for this call.
 * Consumers may perform completed native geometry work here. They must keep
 * any retained raster in their own leased memory. This is not an exposure
 * timestamp or a promise of exactly one callback per sensor frame.
 *
 * SAVE allows stock compression/storage. CONSUMED suppresses this operation
 * and subsequent storage for its stage. A negative result is sticky, fails
 * the processing operation, and suppresses storage until the owner drains.
 * All compression operations for a stage must return a consistent disposition.
 * This adapter supports a single JPEG file per stage (storage selection/mode0 or1).
 * RAW and additional-file graphs must be disabled by the recording owner.
 */
struct x70_record_frame_sink {
    int (*consume)(void *context, const struct x70_record_frame_event *event);
    void *context;
};

/* One recording owner, serialized in task context. The sink and context must
 * live for the operation. Begin before starting the producer; end only after
 * the producer and ALL processing/storage operations have drained. Ending a
 * sink is not a command to stop the producer. Runtime removal retains the
 * region until the owner has fulfilled this contract and ended the sink. */
int x70_record_frame_sink_begin(struct x70_record_frame_sink *sink);
int x70_record_frame_sink_end(struct x70_record_frame_sink *sink);
int x70_record_frame_sink_status(void);
/* Sequence of the most recent JPEG bank successfully published by stock
 * storage. Zero means no publication has completed in this sink lifetime. */
unsigned int x70_record_frame_sink_saved_sequence(void);
unsigned int x70_record_frame_sink_saved_count(void);
/* Processing calls or observed stages not yet retired through storage or terminal
 * native capture release. Stock
 * may retain a completed photo/review object after these owners have drained. */
unsigned int x70_record_frame_sink_pending(void);

/* Optional still processor. Prepare runs after the sink has finalized a saved
 * frame. SelectEncode brackets stock's synchronous compression call. */
void FM_StillCapturePrepare(struct stage_state *, const struct record_image_description *) __attribute__((weak));
void FM_StillCaptureRelease(const struct stage_state *) __attribute__((weak));
void FM_StillCaptureSelectEncode(const struct stage_state *,
                                const struct record_image_description *) __attribute__((weak));

#endif
