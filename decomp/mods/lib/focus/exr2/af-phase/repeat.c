/* Repeat a failed single-point S1 PDAF before publishing its result. */
#include "api.h"
#include "x70mod.h"
#include "x70_af_inputs.h"
#include "x70_af_stock.h"
#include "x70_timer_clock.h"
#include "phase.h"
#include "fm_event.h"
#include "../../include/fm_focus_phase.h"
#include "af_math.h"
#include <string.h>

union operation_engine_buffers;
extern void operation_clear_engine_buffers(union operation_engine_buffers *engine);

/* Explicit local ABI names avoid the generated API's incomplete private
 * union and callback declarations. Every binding is a stock symbol. */
extern int af_pd_extract(void (*complete)(const unsigned int *),
                         struct af_pd_extraction *) __asm__("s53c_raw_begin");
extern void af_pd_dispatch(int channel, int (*handler)(void *, unsigned int),
                           void *payload, unsigned int size)
    __asm__("operation_dispatch_loader_request");
extern void af_pd_unregister(unsigned int) __asm__("interface_unregister_channel");
extern void af_pd_prepare(const unsigned int *, int) __asm__("paf_prepare_extraction");
extern struct { int state; unsigned char reserved[0x7c]; unsigned int *output; }
    af_pd_capture_state __asm__("capture_processing_state");

#define PD_CURVE_SAMPLES 50

FM_NOTICE_EVENT_DEFINE(FM_FocusPhaseExposed);
FM_EVENT_DEFINE(FM_FocusPhaseStarting);
FM_EVENT_DEFINE(FM_FocusPhaseGroupRead);
FM_EVENT_DEFINE(FM_FocusPhaseCombined);

/* The last RAW exposure a feature took. */
static X70_SHARED struct {
    volatile unsigned int epoch;
    unsigned int base, identity[4];
} pd_raw;
static X70_SHARED struct {
    int active, preparing;
    volatile int capture_pending, capture_result;
    unsigned int mask, jobs[2], samples[2], epoch, source_base;
    unsigned int identity[4], retry_epoch, started, budget;
    int late;
    unsigned char *base;
    struct af_pd_extraction extraction[2][8];
    struct af_pd_correlation correlation[2];
    unsigned int completion[2][10];
    unsigned int costs[2][2][4][PD_CURVE_SAMPLES];
    unsigned int metrics[2][4][8];
    unsigned char original[2][PD_GROUP_BYTES], parameters[0x1d4];
    unsigned char original_area[0x1d4], original_selection[0x74];
    unsigned int capture_request[20], capture_output[20];
} pd;
/* The stock requests being handled, for the functions a handler calls. */
static struct af_pd_correlation *reading;
static struct { int channel; int (*handler)(void *, unsigned int);
                struct af_pd_combine *request; unsigned int size; } combining;

void FM_FocusExr2_groupResult(const unsigned char *group, struct FM_FocusPhaseGroup *result)
{
    const unsigned char *work = group + PD_WORK;
    result->quality = *(const unsigned int *)(work + PD_WORK_STATE);
    result->valid_lines = *(const unsigned int *)(work + PD_WORK_VALID_LINES);
    result->flags = *(const unsigned int *)(work + PD_WORK_FLAGS);
    result->defocus = *(const int *)(work + PD_WORK_DEFOCUS);
}

void FM_FocusPhase_group(unsigned int group, struct FM_FocusPhaseGroup *result)
{
    FM_FocusExr2_groupResult(combining.request->group[group], result);
}

/* On-demand S1 uses the processing machine, not the continuous RAW ring.
 * Both stock completion paths reach this helper after publishing RAW fields
 * and before their saved measurement callback. */
void FM_FocusExr2_exposed(void)
{
    capture_processing_register_output_if_enabled();
    FM_FocusPhaseExposed_emit();
}

void FM_FocusPhase_takeExposure(struct FM_FocusPhaseExposure *exposure)
{
    const unsigned int *output = af_pd_capture_state.output;
    pd_raw.base = output[0];
    pd_raw.identity[0] = *(const unsigned short *)((const unsigned char *)output + 0x26);
    pd_raw.identity[1] = output[4];
    pd_raw.identity[2] = output[2];
    pd_raw.identity[3] = output[3];
    __sync_synchronize();
    pd_raw.epoch++;
    exposure->storage = pd_raw.base;
    exposure->count = pd_raw.epoch;
}

static void pd_capture_started(int result) { (void)result; }
static void pd_capture_done(int result)
{
    pd.capture_result = result;
    __sync_synchronize();
    pd.capture_pending = 0;
}

void FM_FocusExr2_measureStart(void *buffers)
{
    const unsigned char *areas;
    struct FM_FocusPhaseStarting starting = {0, 0, 0, 0, 0, 0, 0};
    paf_initialize_area_buffers(buffers);
    FM_FocusExr2_keepBegin(buffers);
    pd.active = 0;
    pd.base = buffers;
    areas = af_pd_request.areas;
    starting.count = s54_s1_hybrid_state.pdaf_sample_count;
    /* Identify S1 by its verified result callback. The regular REC benchmark
     * uses category 0 and six candidate areas in processing mode 2: stock
     * stops at the first failed area. */
    starting.half_press = (unsigned int)af_pd_request.complete == (unsigned int)&s54_capture_s1_pdaf_result;
    starting.described = areas != 0;
    if (areas) {
        int category = *(const int *)areas, mode = *(const int *)(areas + 4);
        starting.point = category == 0 || category == 2;
        starting.groups_known = mode == 0 || mode == 1 || mode == 6;
        starting.areas = areas[8];
        starting.stops_at_first = *(const int *)(areas + 12) == 2;
    }
    FM_FocusPhaseStarting_emit(&starting);
}

int FM_FocusPhase_exposureOwed(void)
{
    return pd.capture_pending;
}

void FM_FocusPhase_record(void)
{
    pd.active = 1;
    pd.mask = 0;
    pd.jobs[0] = pd.jobs[1] = 0;
    pd.epoch = pd_raw.epoch;
    __sync_synchronize();
    pd.source_base = pd_raw.base;
    memcpy(pd.identity, pd_raw.identity, sizeof pd.identity);
}

int FM_FocusExr2_job(void (*complete)(const unsigned int *), struct af_pd_extraction *request)
{
    if (pd.active) {
        unsigned int offset = (unsigned char *)request->curve - pd.base;
        unsigned int group = offset >= 0x2f10;
        if (pd.jobs[group] < FM_FOCUS_PHASE_JOBS)
            pd.extraction[group][pd.jobs[group]++] = *request;
        else pd.active = 0;
    }
    return af_pd_extract(complete, request);
}

static unsigned int *pd_curve(unsigned char *group, unsigned int pass, unsigned int line)
{
    return (unsigned int *)(group + PD_WORK + pass * 0x3e8 + line * 200);
}

static unsigned int group_of(const struct af_pd_correlation *request)
{
    return request->group - pd.base >= 0x2f10;
}

/* Capture unmodified hardware costs before the stock minima/validity code.
 * The stock's scalar totals/saturation are the first eight words per line. */
void FM_FocusExr2_groupRead(int channel, int (*handler)(void *, unsigned int),
                            struct af_pd_correlation *request, unsigned int size)
{
    struct FM_FocusPhaseGroupRead read = {0, 0, 0, 0};
    FM_FocusExr2_keepReading(channel == 7 && size == sizeof *request &&
        (unsigned int)handler == (unsigned int)&paf_correlate_group ? request : 0);
    reading = request;
    if (pd.active) {
        read.recording = 1;
        read.jobs = pd.jobs[group_of(request)];
        read.samples = request->completion[3];
        read.same_exposure = pd_raw.epoch == pd.epoch;
    }
    FM_FocusPhaseGroupRead_emit(&read);
    FM_FocusExr2_keepReading(0);
    af_pd_dispatch(channel, handler, request, size);
}

void FM_FocusPhase_recordGroup(void)
{
    const struct af_pd_correlation *request = reading;
    unsigned int group = group_of(request), count = request->completion[3], pass, line;
    if (!pd.mask) memcpy(pd.parameters, request->area, sizeof pd.parameters);
    pd.correlation[group] = *request;
    memcpy(pd.completion[group], request->completion, sizeof pd.completion[group]);
    pd.samples[group] = count;
    for (pass = 0; pass < 2; pass++)
        for (line = 0; line < 4; line++)
            memcpy(pd.costs[group][pass][line], pd_curve(request->group, pass, line), count * 4);
    for (line = 0; line < 4; line++)
        memcpy(pd.metrics[group][line], request->group + PD_LINE_METRICS + line * PD_LINE_STRIDE, 32);
    pd.mask |= 1U << group;
}

void FM_FocusPhase_stopRecording(void)
{
    pd.active = 0;
}

static int pd_add_frame(unsigned int group, unsigned int frames)
{
    unsigned int pass, line;
    unsigned char *work = pd.correlation[group].group;
    for (pass = 0; pass < 2; pass++)
        for (line = 0; line < 4; line++)
            if (!af_math_accumulate(pd.costs[group][pass][line], pd_curve(work, pass, line),
                                    pd.samples[group], 1)) return 0;
    /* Keep hardware sample counts/ratio units per frame. Only the
     * correlation costs accumulate; AC must not multiply saturation. */
    for (line = 0; line < 4; line++)
        if (!af_math_accumulate(pd.metrics[group][line],
                                (unsigned int *)(work + PD_LINE_METRICS + line * PD_LINE_STRIDE),
                                8, frames)) return 0;
    return 1;
}

static int pd_fresh_frame(void)
{
    unsigned int epoch = pd_raw.epoch;
    /* Repeat the stock measurement packet at the current lens position.
     * Private output/callback storage prevents publication into S1 state.
     * The position-valid flag is zero; stock drive parameters stay intact. */
    if (af_pd_capture_state.state != 1 || !epoch || FM_TimerClock_milliseconds() - pd.started >= pd.budget) return 0;
    pd.capture_pending = 1;
    pd.capture_result = 0;
    if (x70_af_raw_at_rest(pd.capture_request,pd.capture_output,pd_capture_started,pd_capture_done)) {
        pd.capture_pending = 0; return 0;
    }
    while (pd.capture_pending) {
        if (FM_TimerClock_milliseconds() - pd.started >= pd.budget) {
            /* Stock processing states 2..7 accept this cancellation. Private
             * request storage stays owned until its callback retires it. */
            capture_send_event_3f27();
            return 0;
        }
        if (dispatch_delay_ticks(1)) { capture_send_event_3f27(); return 0; }
    }
    __sync_synchronize();
    return pd.capture_result == 0 && pd_raw.epoch != epoch;
}

enum FM_FocusPhaseStatus FM_FocusPhase_expose(void)
{
    if (!pd_fresh_frame()) return FM_FOCUS_PHASE_NO_EXPOSURE;
    return memcmp(pd.identity, pd_raw.identity, sizeof pd.identity) ? FM_FOCUS_PHASE_CHANGED : FM_FOCUS_PHASE_OK;
}

/* Stock preparation owns prefilter retirement after this wait, including
 * on timeout. Ordinary first-frame waits retain their stock -1 argument. */
int FM_FocusExr2_prepareWait(unsigned int mask, unsigned int *event, int timeout)
{
    int result;
    if (pd.preparing) {
        unsigned int elapsed = FM_TimerClock_milliseconds() - pd.started;
        if (elapsed >= pd.budget) { pd.late = 1; return -50; }
        timeout = pd.budget - elapsed;
        if (timeout > 10) timeout = 10;
    }
    result = dispatch_wait_current_all(mask, event, timeout);
    if (pd.preparing && result) pd.late = 1;
    return result;
}

enum FM_FocusPhaseStatus FM_FocusPhase_prepare(void)
{
    unsigned int input[8], delta, group;
    pd.late = 0;
    pd.retry_epoch = pd_raw.epoch;
    group = pd.mask & 1 ? 0 : 1;
    memcpy(input, pd.extraction[group][0].input, sizeof input);
    delta = pd_raw.base - pd.source_base;
    input[0] += delta;
    input[1] += delta;
    pd.preparing = 1;
    af_pd_prepare(input, *(const int *)af_pd_request.areas);
    pd.preparing = 0;
    if (pd.late || pd_raw.epoch != pd.retry_epoch) return FM_FOCUS_PHASE_LATE;
    /* Restore A parameters each frame; group B scales them exactly once. */
    memcpy(combining.request->area, pd.parameters, sizeof pd.parameters);
    return FM_FOCUS_PHASE_OK;
}

static enum FM_FocusPhaseStatus pd_acquire(unsigned int group, unsigned int frames)
{
    unsigned int job, event;
    unsigned int delta = pd_raw.base - pd.source_base;
    unsigned char *work = pd.correlation[group].group;
    operation_clear_engine_buffers((void *)work);
    for (job = 0; job < FM_FOCUS_PHASE_JOBS; job++) {
        struct af_pd_extraction *request = &pd.extraction[group][job];
        unsigned int first = request->input[0], second = request->input[1];
        unsigned int elapsed = FM_TimerClock_milliseconds() - pd.started, timeout;
        if (elapsed >= pd.budget) return FM_FOCUS_PHASE_LATE;
        timeout = pd.budget - elapsed;
        if (timeout > 10) timeout = 10;
        /* Preserve the stock crop relative to the newly completed ring record.
         * Request storage is persistent until the IRQ callback finishes. */
        request->input[0] += delta;
        request->input[1] += delta;
        request->samples[0] = request->samples[1] = 0;
        if (af_pd_extract(paf_extraction_complete, request) ||
            dispatch_wait_current_all(1, &event, timeout)) {
            /* Exactly the ISR's stock unregister/release sequence; retire the
             * request before restoring any RAM that the IRQ could write. */
            af_pd_unregister(0x25);
            hw_fff240_release();
            request->input[0] = first;
            request->input[1] = second;
            return FM_FOCUS_PHASE_LATE;
        }
        request->input[0] = first;
        request->input[1] = second;
        if (pd_raw.epoch != pd.retry_epoch ||
            memcmp(pd.correlation[group].completion, pd.completion[group], 40))
            return FM_FOCUS_PHASE_CHANGED;
    }
    return pd_add_frame(group, frames) ? FM_FOCUS_PHASE_OK : FM_FOCUS_PHASE_RANGE;
}

enum FM_FocusPhaseStatus FM_FocusPhase_addGroup(unsigned int group, unsigned int exposures)
{
    enum FM_FocusPhaseStatus status = pd_acquire(group, exposures);
    if (status != FM_FOCUS_PHASE_OK) return status;
    if (group == 1 && combining.request->mode != 1) {
        struct { int category; void *area; } scaling;
        scaling.category = *(const int *)af_pd_request.areas;
        scaling.area = combining.request->area;
        af_pd_dispatch(7, (int (*)(void *,unsigned int))paf_scale_group_b_thresholds, &scaling, 8);
    }
    af_pd_dispatch(7, (int (*)(void *,unsigned int))paf_correlate_group, &pd.correlation[group], 0x10);
    return FM_FOCUS_PHASE_OK;
}

unsigned int FM_FocusPhase_combine(int only_a)
{
    struct af_pd_combine *request = combining.request;
    int mode = request->mode;
    if (only_a) request->mode = 0;
    af_pd_dispatch(combining.channel, combining.handler, request, combining.size);
    if (only_a) request->mode = mode;
    return *(unsigned int *)(request->selection + 4);
}

void FM_FocusPhase_startRepeat(unsigned int budget_ms)
{
    struct af_pd_combine *request = combining.request;
    unsigned int group;
    memcpy(pd.original_area, request->area, sizeof pd.original_area);
    memcpy(pd.original_selection, request->selection, sizeof pd.original_selection);
    for (group = 0; group < 2; group++)
        memcpy(pd.original[group], request->group[group], PD_GROUP_BYTES);
    pd.budget = budget_ms;
    pd.started = FM_TimerClock_milliseconds();
}

unsigned int FM_FocusPhase_repeatTime(void)
{
    return FM_TimerClock_milliseconds() - pd.started;
}

void FM_FocusPhase_restore(void)
{
    struct af_pd_combine *request = combining.request;
    unsigned int group;
    for (group = 0; group < 2; group++)
        memcpy(request->group[group], pd.original[group], PD_GROUP_BYTES);
    memcpy(request->area, pd.original_area, sizeof pd.original_area);
    memcpy(request->selection, pd.original_selection, sizeof pd.original_selection);
    memcpy(request->work, pd.original_selection, sizeof pd.original_selection);
}

void FM_FocusExr2_combine(int channel, int (*handler)(void *, unsigned int),
                          struct af_pd_combine *request, unsigned int size)
{
    struct FM_FocusPhaseCombined combined;
    af_pd_dispatch(channel, handler, request, size);
    if (!pd.active) return;
    pd.active = 0;
    combining.channel = channel; combining.handler = handler;
    combining.request = request; combining.size = size;
    combined.flags = *(unsigned int *)(request->selection + 0x38);
    combined.group = *(unsigned int *)request->selection;
    combined.quality = *(unsigned int *)(request->selection + 4);
    combined.recorded = pd.mask;
    combined.asked = request->mode == 0 ? 1U : request->mode == 1 ? 2U : 3U;
    combined.asked_both = request->mode == 6;
    combined.defocus = combined.group > 1 || !(pd.mask & (1U << combined.group)) ? 0 :
        *(const short *)(request->selection + 0xc) - (short)pd.correlation[combined.group].position;
    FM_FocusPhaseCombined_emit(&combined);
}

FM_HOOK_BL((unsigned int)&paf_task + 0xdc, FM_FocusExr2_measureStart);
FM_HOOK_BL((unsigned int)&paf_task + 0x424, FM_FocusExr2_job);
FM_HOOK_BL((unsigned int)&paf_task + 0x588, FM_FocusExr2_groupRead);
FM_HOOK_BL((unsigned int)&paf_task + 0x6a0, FM_FocusExr2_combine);
FM_HOOK_BL((unsigned int)&paf_prepare_extraction + 0xc4, FM_FocusExr2_prepareWait);
FM_HOOK_BL((unsigned int)&capture_processing_complete_average + 0x11c, FM_FocusExr2_exposed);
FM_HOOK_BL((unsigned int)&capture_processing_publish_sample + 0x94, FM_FocusExr2_exposed);
