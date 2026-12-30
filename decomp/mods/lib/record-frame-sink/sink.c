#include "x70mod.h"
#include "x70_lifetime.h"
#include "x70_record_frame_sink.h"
#include "imaging/pipeline/record_capture_compression.h"
#include "capture/reccont/record_capture_file.h"
#include "capture/reccont/record_object_notify.h"

struct record_capture_file_stage;
struct record_capture_file_request;
extern int record_prepare_capture_compression(struct stage_state *,
    const struct record_image_description *, int, const struct record_compression_request *,
    const struct record_image_description *, int *, int);
extern int record_prepare_direct_capture_compression(struct stage_state *,
    const struct record_compression_request *, const struct record_image_description *,
    const struct record_image_description *, int *);
extern void record_process_capture_dimensions(struct record_capture_file_stage *, int,
    const struct record_capture_file_request *, int *);
extern int record_publish_capture_file_bank(struct record_capture_file_stage *, int, int *);
extern int record_prepare_capture_planes(struct stage_state *, struct record_image_description *,
    struct record_image_description *, struct record_image_description *, int);
extern void rec_stage_compress_capture(void), rec_stage_compress_direct_capture(void);
extern void rec_stage_store_capture_file(void), rec_stage_publish_capture_file_bank(void);
extern void rec_stage_prepare_capture_planes(void);
extern void record_background_render_tracker(void);
struct current_frame_capture_view;
extern struct current_frame_capture_view *record_current_capture(unsigned int);
extern int record_current_release_frame(unsigned int);
extern void record_current_teardown_selected_capture(void);
extern void record_current_release_selected_capture_resources(void);
extern void record_current_release_capture_processing(unsigned int, int);

/* Stage addresses are stable through their compression and storage graph.
 * A slot describes a stage's current disposition, not a retained image. */
enum { STAGES = 16 };
enum { ASYNC_CALLBACKS = 16 };
X70_SHARED static struct {
    struct stage_state *stage;
    int disposition;
    unsigned int sequence;
    unsigned int writer_pending;
} stages[STAGES];
struct x70_async_writer_owner {
    struct record_operation_callback proxy;
    struct record_operation_callback *original;
    struct stage_state *stage;
    unsigned int active, terminal;
};
X70_SHARED static struct x70_async_writer_owner async_owners[ASYNC_CALLBACKS];
X70_SHARED static struct x70_record_frame_sink *owner;
X70_SHARED static unsigned int entered;
X70_SHARED static unsigned int sequence;
X70_SHARED static int failure, hold;
X70_SHARED static volatile unsigned int async_lock;
X70_SHARED static unsigned int async_count;
X70_SHARED static unsigned int saved_sequence, saved_count;

static unsigned int async_lock_acquire(void)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid if" : "=r"(cpsr) :: "memory");
    while (__sync_lock_test_and_set(&async_lock, 1)) { }
    return cpsr;
}

static void async_lock_release(unsigned int cpsr)
{
    __sync_lock_release(&async_lock);
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
}

static void fail_with(int status)
{
    if (status >= 0) status = -5;
    __sync_bool_compare_and_swap(&failure, 0, status);
}

static unsigned int async_pending(void)
{
    unsigned int count, cpsr = async_lock_acquire();
    count = async_count; async_lock_release(cpsr);
    return count;
}

static void async_writer_callback(struct record_operation_callback *proxy_request,
    int mode, int argument);

static int async_writer_active(const struct x70_async_writer_owner *slot)
{
    int active;
    unsigned int cpsr = async_lock_acquire();
    active = slot->active != 0; async_lock_release(cpsr);
    return active;
}

static int retained(void *unused)
{
    (void)unused;
    return owner || entered || async_pending() ? X70_LIFETIME_BUSY : 0;
}
int x70_record_frame_sink_status(void) { return failure; }
unsigned int x70_record_frame_sink_saved_sequence(void) { return saved_sequence; }
unsigned int x70_record_frame_sink_saved_count(void) { return saved_count; }
unsigned int x70_record_frame_sink_pending(void)
{
    unsigned int i, pending = entered;
    for (i = 0; i < STAGES; ++i) if (stages[i].stage) ++pending;
    return pending + async_pending();
}

int x70_record_frame_sink_begin(struct x70_record_frame_sink *sink)
{
    unsigned int i;
    unsigned int cpsr;
    if (!sink || !sink->consume) return -22;
    if (owner || entered || async_pending()) return -16;
    hold = x70_lifetime_hold(retained, 0);
    if (hold < 0) return hold;
    failure = 0;
    sequence = 0;
    saved_sequence = saved_count = 0;
    for (i = 0; i < STAGES; ++i) stages[i].stage = 0;
    cpsr = async_lock_acquire();
    for (i = 0; i < ASYNC_CALLBACKS; ++i) async_owners[i] = (struct x70_async_writer_owner){0};
    async_count = 0;
    async_lock_release(cpsr);
    __sync_synchronize();
    owner = sink;
    return 0;
}

int x70_record_frame_sink_end(struct x70_record_frame_sink *sink)
{
    if (!sink || owner != sink) return -22;
    if (entered || async_pending() || x70_record_frame_sink_pending()) return -16;
    owner = 0;
    __sync_synchronize();
    x70_lifetime_release(hold);
    hold = 0;
    return 0;
}

static int consume(struct stage_state *stage, const struct record_image_description *image,
    const struct record_compression_request *request, int direct, unsigned int kind)
{
    struct x70_record_frame_event event;
    unsigned int i, free_slot = STAGES;
    int decision;
    if (!owner) return X70_RECORD_FRAME_SAVE;
    if (failure) return failure;
    if (!stage || !image || !request) return failure = -22;
    for (i = 0; i < STAGES; ++i) {
        if (stages[i].stage == stage) break;
        if (!stages[i].stage && free_slot == STAGES) free_slot = i;
    }
    if (i == STAGES) i = free_slot;
    if (i == STAGES) return failure = -28;
    if (!stages[i].stage) {
        if (++sequence == 0) return failure = -75;
        stages[i].sequence = sequence;
        stages[i].writer_pending = 0;
    }
    event.stage = stage; event.image = image;
    event.mode = request->mode; event.source = request->source; event.direct = direct;
    event.sequence = stages[i].sequence; event.kind = kind;
    decision = owner->consume(owner->context, &event);
    if (decision < 0) return failure = decision;
    if (decision != X70_RECORD_FRAME_SAVE && decision != X70_RECORD_FRAME_CONSUMED)
        return failure = -22;
    if (stages[i].stage && stages[i].disposition != decision)
        return failure = -22;
    stages[i].stage = stage;
    stages[i].disposition = decision;
    return decision;
}

static int suppress_storage(struct stage_state *stage)
{
    unsigned int i;
    if (!owner) return 0;
    if (failure) return 1;
    for (i = 0; i < STAGES; ++i)
        if (stages[i].stage == stage) return stages[i].disposition == X70_RECORD_FRAME_CONSUMED;
    /* Storage without its producer observation is not an ordinary photo. */
    failure = -5;
    return 1;
}

static void retired(struct stage_state *stage)
{
    unsigned int i;
    for (i = 0; i < STAGES; ++i)
        if (stages[i].stage == stage) { stages[i].stage = 0; stages[i].writer_pending = 0; return; }
}

static void record_saved(struct stage_state *stage)
{
    unsigned int i;
    for (i = 0; i < STAGES; ++i)
        if (stages[i].stage == stage) {
            if (saved_sequence != stages[i].sequence) {
                saved_sequence = stages[i].sequence;
                ++saved_count;
            }
            return;
        }
}

static struct x70_async_writer_owner *async_writer_reserve(
    struct record_operation_callback *original, struct stage_state *stage)
{
    unsigned int i, j;
    unsigned int cpsr;
    struct x70_async_writer_owner *slot = 0;
    if (!original || !original->callback) return 0;
    cpsr = async_lock_acquire();
    for (i = 0; i < ASYNC_CALLBACKS; ++i) {
        if (!async_owners[i].active) {
            slot = &async_owners[i];
            slot->proxy.operation = original->operation;
            slot->proxy.callback = async_writer_callback;
            slot->original = original;
            slot->stage = stage;
            slot->terminal = 0;
            slot->active = 1;
            ++async_count;
            for (j = 0; j < STAGES; ++j)
                if (stages[j].stage == stage) { stages[j].writer_pending = 1; break; }
            break;
        }
    }
    async_lock_release(cpsr);
    return slot;
}

static void async_writer_callback(struct record_operation_callback *proxy_request,
    int mode, int argument)
{
    struct x70_async_writer_owner *slot = (struct x70_async_writer_owner *)proxy_request;
    struct record_operation_callback *original;
    struct stage_state *stage = 0;
    void (*callback)(struct record_operation_callback *, int, int);
    int valid;
    unsigned int cpsr;
    __sync_fetch_and_add(&entered, 1);
    cpsr = async_lock_acquire();
    valid = (unsigned int)slot >= (unsigned int)&async_owners[0] &&
        (unsigned int)slot < (unsigned int)&async_owners[ASYNC_CALLBACKS] &&
        slot->active && !slot->terminal;
    original = valid ? slot->original : 0;
    if (valid && mode == 2) slot->terminal = 1;
    async_lock_release(cpsr);
    if (!valid || !original || !(callback = original->callback)) {
        fail_with(-22);
        __sync_fetch_and_sub(&entered, 1);
        return;
    }
    callback(original, mode, argument);
    if (mode == 2) {
        if (argument != 0) fail_with(argument);
        cpsr = async_lock_acquire();
        if (slot->active) {
            stage = slot->stage;
            slot->active = 0;
            slot->terminal = 0;
            slot->original = 0;
            slot->stage = 0;
            if (async_count) --async_count;
        }
        async_lock_release(cpsr);
        if (stage) {
            unsigned int i;
            for (i = 0; i < STAGES; ++i)
                if (stages[i].stage == stage) { stages[i].writer_pending = 0; break; }
        }
        if (!argument && stage) {
            if (!failure) record_saved(stage);
            retired(stage);
        }
    }
    __sync_fetch_and_sub(&entered, 1);
}

/* Discarded frames can leave processing without a storage operation. Native
 * capture release is the terminal boundary for that capture token; an
 * operation-complete notification alone is insufficient. */
int x70_frame_sink_release_frame(unsigned int index)
{
    struct stage_state *stage = 0;
    int result;
    __sync_fetch_and_add(&entered, 1);
    if ((owner || FM_StillCaptureRelease) && index < 201)
        stage = (struct stage_state *)record_current_capture(index);
    result = record_current_release_frame(index);
    if (!result && stage && FM_StillCaptureRelease)
        FM_StillCaptureRelease(stage);
    if (!result && stage && owner) {
        unsigned int i;
        for (i = 0; i < STAGES; ++i)
            if (stages[i].stage == stage) {
                if (!stages[i].writer_pending) retired(stage);
                break;
            }
    }
    __sync_fetch_and_sub(&entered, 1);
    return result;
}

int x70_frame_sink_compress(struct stage_state *stage, const struct record_image_description *image,
    int enabled, const struct record_compression_request *request,
    const struct record_image_description *auxiliary, int *output, int dimensions)
{
    int decision, result;
    __sync_fetch_and_add(&entered, 1);
    decision = consume(stage, image, request, 0, X70_RECORD_FRAME_ENCODE);
    if (decision) { if (output) *output = 0; result = decision < 0 ? 0 : 1; }
    else {
        if (FM_StillCaptureSelectEncode)
            FM_StillCaptureSelectEncode(stage, image);
        result = record_prepare_capture_compression(stage, image, enabled, request, auxiliary, output, dimensions);
        if (FM_StillCaptureSelectEncode)
            FM_StillCaptureSelectEncode(0, 0);
    }
    __sync_fetch_and_sub(&entered, 1);
    return result;
}

int x70_frame_sink_compress_direct(struct stage_state *stage, const struct record_compression_request *request,
    const struct record_image_description *image, const struct record_image_description *auxiliary,
    int *output)
{
    int decision, result;
    __sync_fetch_and_add(&entered, 1);
    decision = consume(stage, image, request, 1, X70_RECORD_FRAME_ENCODE);
    if (decision) { if (output) *output = 0; result = decision < 0 ? 0 : 1; }
    else {
        if (FM_StillCaptureSelectEncode)
            FM_StillCaptureSelectEncode(stage, image);
        result = record_prepare_direct_capture_compression(stage, request, image, auxiliary, output);
        if (FM_StillCaptureSelectEncode)
            FM_StillCaptureSelectEncode(0, 0);
    }
    __sync_fetch_and_sub(&entered, 1);
    return result;
}

static int prepare_capture_planes(struct stage_state *stage, struct record_image_description *input,
    struct record_image_description *output, struct record_image_description *auxiliary, int enabled,
    int final_image)
{
    int result, decision;
    struct record_compression_request request = {0, 0, 0};
    __sync_fetch_and_add(&entered, 1);
    decision = owner ? consume(stage, input, &request, 0, X70_RECORD_FRAME_DEVELOPED) : 0;
    if (final_image && decision == X70_RECORD_FRAME_SAVE && FM_StillCapturePrepare)
        FM_StillCapturePrepare(stage, input);
    result = decision < 0 ? 0 : record_prepare_capture_planes(stage, input, output, auxiliary, enabled);
    __sync_fetch_and_sub(&entered, 1);
    return result;
}

int x70_frame_sink_prepare(struct stage_state *stage, struct record_image_description *input,
    struct record_image_description *output, struct record_image_description *auxiliary, int enabled)
{
    return prepare_capture_planes(stage, input, output, auxiliary, enabled, 1);
}

int FM_RecordFrameSinkPrepareTracker(struct stage_state *stage, struct record_image_description *input,
    struct record_image_description *output, struct record_image_description *auxiliary, int enabled)
{
    /* The tracker downsamples operands for alignment before the final image. */
    return prepare_capture_planes(stage, input, output, auxiliary, enabled, 0);
}

void x70_frame_sink_store(struct record_capture_file_stage *stage, int selection,
    const struct record_capture_file_request *request, int *output)
{
    struct x70_async_writer_owner *async = 0;
    struct record_capture_file_request copied_request;
    struct record_operation_callback *original = 0;
    int suppress;
    __sync_fetch_and_add(&entered, 1);
    if (owner && selection != 0 && selection != 1) failure = -95;
    suppress = suppress_storage((struct stage_state *)stage);
    if (suppress) {
        if (output) *output = 0;
        /* rec_stage_store_capture_file's original no-file branch completes
         * both phases of an asynchronous capture operation without invoking
         * the writer.
         * The native asynchronous caller expects both phases even when no
         * file is produced. */
        /* Completion is an ownership boundary even when this sink has
         * already failed. Withholding these phases strands stock processing. */
        if (request && request->operation == 1) {
            struct record_operation_callback *operation =
                (struct record_operation_callback *)(unsigned int)request->argument;
            if (!operation || !operation->callback) failure = -22;
            else {
                operation->callback(operation, 1, 0);
                operation->callback(operation, 2, 0);
            }
        }
    }
    else if (owner && request && request->operation == 1) {
        original = (struct record_operation_callback *)(unsigned int)request->argument;
        async = async_writer_reserve(original, (struct stage_state *)stage);
        if (!async) {
            fail_with(original ? -28 : -22);
            if (output) *output = 0;
        } else {
            copied_request = *request;
            copied_request.argument = (int)(unsigned int)&async->proxy;
            if (output) *output = 0;
            record_process_capture_dimensions(stage, selection, &copied_request, output);
            if (output && *output != 0) fail_with(*output);
        }
    } else {
        record_process_capture_dimensions(stage, selection, request, output);
        if (owner && output && *output != 0) fail_with(*output);
        else if (owner && output && *output == 0) {
            record_saved((struct stage_state *)stage);
        }
    }
    if (owner && (!async || !async_writer_active(async))) retired((struct stage_state *)stage);
    __sync_fetch_and_sub(&entered, 1);
}

int x70_frame_sink_publish(struct record_capture_file_stage *stage, int mode, int *output)
{
    unsigned int i, stage_sequence = 0;
    int result, suppressed;
    __sync_fetch_and_add(&entered, 1);
    if (owner && mode != 0 && mode != 1) failure = -95;
    for (i = 0; i < STAGES; ++i)
        if (stages[i].stage == (struct stage_state *)stage) stage_sequence = stages[i].sequence;
    if (owner && !stage_sequence && saved_sequence) {
        /* The continuous-capture graph completes the JPEG in the async write
         * callback and does not always invoke publication. Accept that
         * already-recorded carrier here without claiming another save. */
        if (output) *output = 0;
        __sync_fetch_and_sub(&entered, 1);
        return 1;
    }
    suppressed = suppress_storage((struct stage_state *)stage);
    if (suppressed) {
        if (output) *output = 0;
        result = 1;
    } else result = record_publish_capture_file_bank(stage, mode, output);
    if (owner && output && *output != 0) fail_with(*output);
    if (owner && !suppressed && result > 0 && (!output || *output == 0) && stage_sequence)
        record_saved((struct stage_state *)stage);
    if (owner) retired((struct stage_state *)stage);
    __sync_fetch_and_sub(&entered, 1);
    return result;
}

FM_HOOK_CALL(rec_stage_compress_capture,record_prepare_capture_compression,1,x70_frame_sink_compress);
FM_HOOK_CALL(rec_stage_compress_direct_capture,record_prepare_direct_capture_compression,1,x70_frame_sink_compress_direct);
FM_HOOK_CALL(rec_stage_store_capture_file,record_process_capture_dimensions,1,x70_frame_sink_store);
FM_HOOK_CALL(rec_stage_publish_capture_file_bank,record_publish_capture_file_bank,1,x70_frame_sink_publish);
FM_HOOK_CALL(rec_stage_prepare_capture_planes,record_prepare_capture_planes,1,x70_frame_sink_prepare);
FM_HOOK_CALL(record_background_render_tracker,record_prepare_capture_planes,1,FM_RecordFrameSinkPrepareTracker);
FM_HOOK_CALL(record_background_render_tracker,record_prepare_capture_planes,2,FM_RecordFrameSinkPrepareTracker);
FM_HOOK_CALL(record_current_teardown_selected_capture,record_current_release_frame,1,x70_frame_sink_release_frame);
FM_HOOK_CALL(record_current_release_selected_capture_resources,record_current_release_frame,1,x70_frame_sink_release_frame);
FM_HOOK_CALL(record_current_release_capture_processing,record_current_release_frame,1,x70_frame_sink_release_frame);
