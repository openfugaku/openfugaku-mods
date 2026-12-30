/* X70 1.10 capture observations. Preserve stock arguments and results. */
#include "../../../include/fm_capture_events.h"
#include "fm_hook.h"
#include "fm_trace.h"
#include "fm_event.h"
#include "fm_still_run_events.h"
#include "x70_record_half_press.h"
#include "media/metadata.h"
#include "control/af/profile/profile_policy.h"

X70_SHARED struct FM_CaptureJournal FM_CaptureLog;
X70_SHARED FM_CriticalLock FM_CaptureGuard;
X70_SHARED volatile unsigned FM_CaptureRows[2];

extern volatile unsigned diagnostic_trace_tick_register;
unsigned FM_CaptureTicks(void) { return diagnostic_trace_tick_register; }

static FM_CaptureObserver notify;
void FM_CaptureObserve(FM_CaptureObserver observer) { notify = observer; }
static void record(unsigned stage, unsigned detail, unsigned value)
{
    if (notify) notify(stage, detail, value);
}

static void half(const struct x70_record_half_press_event *e)
{
    record(e->kind == X70_RECORD_HALF_PRESS_REQUEST ? FM_CAPTURE_HALF :
                     FM_CAPTURE_HALF_DONE, e->kind == X70_RECORD_HALF_PRESS_REQUEST ? e->status : e->code, e->token);
}
static void subscribe(void) { (void)x70_record_half_press_observe(half); }
FM_ON(FM_BootScreenOn, subscribe);

void FM_CaptureFocus(unsigned packet, unsigned b, unsigned c, unsigned d)
{
    const struct s54_s1_focus_result_packet *result = (const void *)packet;
    record(FM_CAPTURE_FOCUS, result->completion_class, result->target_is_valid);
}
FM_HOOK_ENTRY_ARGS_OBSERVER(s54_commit_s1_focus_result, FM_CaptureFocus, FM_STOCK_WORD(s54_commit_s1_focus_result));

void FM_CaptureExpose(unsigned first, unsigned code, unsigned third, unsigned fourth)
{
    record(FM_CAPTURE_EXPOSE, code & 0xffff, first);
}
FM_HOOK_ENTRY_ARGS_OBSERVER(record_current_exposure_message, FM_CaptureExpose, FM_STOCK_WORD(record_current_exposure_message));

extern void record_current_dispatch_capture_operation(unsigned index, unsigned operation);
extern int record_current_open_reserve_resource(unsigned index, unsigned operation);
static int reserve(unsigned index, unsigned operation)
{
    record(FM_CAPTURE_RESERVE, operation, index);
    int result = record_current_open_reserve_resource(index, operation);
    record(FM_CAPTURE_RESERVED, operation, result);
    return result;
}
FM_HOOK_CALL(record_current_dispatch_capture_operation, record_current_open_reserve_resource, 1, reserve);

extern void record_resolve_group_operation(void);
extern int dispatch_wait_current_all(unsigned mask, unsigned *events, int timeout);
static int wait_for_space(unsigned mask, unsigned *events, unsigned timeout)
{
    record(FM_CAPTURE_WAIT, mask, timeout);
    FM_Trace_mark(FM_TRACE_wait_begin, mask, timeout);
    int result = dispatch_wait_current_all(mask, events, timeout);
    FM_Trace_mark(FM_TRACE_wait_end, mask, result);
    record(FM_CAPTURE_WAKE, mask, result);
    return result;
}
FM_HOOK_CALL(record_resolve_group_operation, dispatch_wait_current_all, 1, wait_for_space);

static void start(const struct FM_StillRunStarting *e)
{
    record(e->encoded_again ? FM_CAPTURE_REUSE : FM_CAPTURE_PROCESS,
                     e->width, (unsigned)e->pixels);
}
FM_ON(FM_StillRunStarting, start);
static void finish(const struct FM_StillRunFinished *e)
{
    record(e->completed ? FM_CAPTURE_PROCESSED : FM_CAPTURE_REJECTED,
                     e->encoded_again, e->run);
}
FM_ON(FM_StillRunFinished, finish);

/* metadata_start_compression waits indefinitely for reserved object 109.
 * A nonzero return enters a stock stop loop, so record it before returning. */
extern void metadata_start_compression(unsigned, struct metadata_request *, void (*)(int));
extern int dispatch_wait_reserved_timed(unsigned id, int timeout);
static int acquire_encoder(unsigned id, int timeout)
{
    FM_Trace_mark(FM_TRACE_semaphore_begin, id, timeout);
    int result = dispatch_wait_reserved_timed(id, timeout);
    FM_Trace_mark(FM_TRACE_semaphore_end, id, result);
    return result;
}
FM_HOOK_CALL(metadata_start_compression, dispatch_wait_reserved_timed, 1, acquire_encoder);

extern int dispatch_signal_reserved_wait(unsigned id);
static int signal_encoder(unsigned id)
{
    FM_Trace_mark(FM_TRACE_wake, id, 0);
    return dispatch_signal_reserved_wait(id);
}

extern void metadata_submit_compression(struct metadata_request *);
extern void channel8_submit_request(struct metadata_channel *);
static void submit(struct metadata_channel *channel)
{
    const struct metadata_request *r = (const void *)((const char *)channel -
                                    __builtin_offsetof(struct metadata_request, channel_a0));
    unsigned kind = channel->width_00 > 1920 ? FM_CAPTURE_PRIMARY :
                    channel->width_00 == 1920 ? FM_CAPTURE_PREVIEW : FM_CAPTURE_THUMBNAIL;
    record(kind, r->index_08, channel->desired_10);
    unsigned attempt = r->index_08;
    FM_Trace_mark(FM_TRACE_jpeg_begin, attempt, channel->desired_10);
    channel8_submit_request(channel);
    FM_Trace_mark(FM_TRACE_jpeg_end, attempt, 0);
}
FM_HOOK_CALL(metadata_submit_compression, channel8_submit_request, 1, submit);

/* This must precede the stock test at +0x1c. The message payload lives
 * only for this dispatch. The original handler retains its own comparison. */
void FM_CaptureCallback(unsigned request, unsigned b, unsigned c, unsigned d)
{
    const struct metadata_async_event *e = (const void *)request;
    unsigned word = e->parent_18->busy_04;
    record(word == 1 ? FM_CAPTURE_INVALID_MESSAGE : FM_CAPTURE_CALLBACK,
                     e->state_1c->request_28->index_08, word);
}
FM_HOOK_ENTRY_ARGS_OBSERVER(metadata_async_completed, FM_CaptureCallback, FM_STOCK_WORD(metadata_async_completed));
FM_HOOK_CALL(metadata_async_completed, dispatch_signal_reserved_wait, 1, signal_encoder);

extern int metadata_complete_request(struct metadata_request *);
extern int metadata_retry_compression_result(struct metadata_request *);
static int result(struct metadata_request *r)
{
    unsigned bytes = r->channel_a0.produced_18, attempt = r->index_08;
    int status = metadata_retry_compression_result(r);
    record(status < 0 ? FM_CAPTURE_FAILED : status ? FM_CAPTURE_RETRY :
                     FM_CAPTURE_RESULT, attempt, bytes);
    return status;
}
FM_HOOK_CALL(metadata_complete_request, metadata_retry_compression_result, 1, result);

extern void dcfu_write_pending_file(int, unsigned);
extern void dcfu_write_pending_channel(int, unsigned);
extern void dcfu_finish_pending_transfer(void);
extern void storage_write_file_async(void (*)(int, int), void *, unsigned, const void *);
static void writing(void (*callback)(int, int), void *handle, unsigned size, const void *data)
{
    record(FM_CAPTURE_WRITE, 0, size);
    storage_write_file_async(callback, handle, size, data);
}
FM_HOOK_CALL(dcfu_write_pending_file, storage_write_file_async, 1, writing);
FM_HOOK_CALL(dcfu_write_pending_channel, storage_write_file_async, 1, writing);
FM_HOOK_CALL(dcfu_finish_pending_transfer, storage_write_file_async, 1, writing);

extern void dcfu_invoke_pending_callback(int, int, int);
static void written(int position, int phase, int status)
{
    record(status ? FM_CAPTURE_WRITE_ERROR : FM_CAPTURE_WRITTEN,
                     (unsigned)position << 8 | (phase & 255), status);
    dcfu_invoke_pending_callback(position, phase, status);

}
FM_HOOK_CALL(dcfu_finish_pending_transfer, dcfu_invoke_pending_callback, 1, written);
FM_HOOK_CALL(dcfu_finish_pending_transfer, dcfu_invoke_pending_callback, 2, written);
FM_HOOK_CALL(dcfu_finish_pending_transfer, dcfu_invoke_pending_callback, 3, written);
FM_HOOK_CALL(dcfu_finish_pending_transfer, dcfu_invoke_pending_callback, 4, written);
