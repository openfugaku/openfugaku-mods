/* The dsp-jobs provider over a modeled DSP. It keeps the order a camera
 * provider keeps: the latch, then the slot against its backup (RAM reads),
 * one poll of the stock lock, the slot composed, the completion armed, the
 * job, then the completion disarmed before the signal is cleared, the slot
 * put back and the lock settled. */
#include <string.h>

#include "fm_event.h"
#include "fm_memory.h"
#include "fm_dsp_jobs_host.h"
#include "../include/target/fm_dsp_jobs_provider.h"

#define SLOT_BYTES 64u
#define LOCAL_ALIGNMENT 16u
#define START_STAGE_LOAD 1u

static const struct FM_DspJobsHostBody *body;
static struct FM_DspJobsHostFaults faults;
static struct FM_DspJobsHostTrace trace;
static uint8_t slot[SLOT_BYTES], backup[SLOT_BYTES];
static uint8_t local[FM_DSP_JOBS_HOST_LOCAL_BYTES];

void FM_DspJobsHost_powerOn(const struct FM_DspJobsHostBody *chosen)
{
    unsigned int i;
    body = chosen;
    faults = (struct FM_DspJobsHostFaults){0};
    for (i = 0; i < SLOT_BYTES; ++i) slot[i] = backup[i] = (uint8_t)i;
    trace = (struct FM_DspJobsHostTrace){.slot_is_stock = true, .core_idle = true};
}

void FM_DspJobsHost_setFaults(const struct FM_DspJobsHostFaults *chosen)
{
    faults = chosen ? *chosen : (struct FM_DspJobsHostFaults){0};
}

struct FM_DspJobsHostTrace FM_DspJobsHost_trace(void)
{
    struct FM_DspJobsHostTrace now = trace;
    now.slot_is_stock = !memcmp(slot, backup, SLOT_BYTES);
    return now;
}

uint8_t *FM_DspJobsHost_memory(uint64_t address, uint32_t bytes)
{
    uint64_t offset;
    if (!body || !body->physical || address < body->physical_base) return 0;
    offset = address - body->physical_base;
    if (offset > body->physical_bytes || bytes > body->physical_bytes - offset) return 0;
    return body->physical + offset;
}

struct FM_DspJobsProviderLimits FM_DspJobs_providerLimits(void)
{
    if (!body) return (struct FM_DspJobsProviderLimits){0};
    return (struct FM_DspJobsProviderLimits){
        .available = body->available,
        .dsp_writes_memory = body->dsp_writes_memory,
        .cleans_caches_at_start = body->cleans_caches_at_start,
        .longest_deadline_ms = body->longest_deadline_ms,
        .region_alignment = body->region_alignment,
    };
}

int FM_DspJobs_providerMayBlock(void)
{
    return body && body->may_block;
}

static uint32_t aligned(uint32_t bytes)
{
    return (bytes + LOCAL_ALIGNMENT - 1u) & ~(LOCAL_ALIGNMENT - 1u);
}

/* The program's inputs and outputs fit local memory at their declared sizes. */
static int fits(const struct FM_DspProgram *program)
{
    uint32_t used = 0;
    int i;
    if (program->input_count > (int)FM_DSP_JOBS_HOST_MOST_BLOCKS ||
        program->output_count > (int)FM_DSP_JOBS_HOST_MOST_BLOCKS)
        return 0;
    for (i = 0; i < program->input_count; ++i) used += aligned(program->input_bytes[i]);
    for (i = 0; i < program->output_count; ++i) used += aligned(program->output_bytes[i]);
    return used <= FM_DSP_JOBS_HOST_LOCAL_BYTES;
}

int FM_DspJobs_providerRuns(const struct FM_DspProgram *program)
{
    const struct FM_DspJobsHostImage *image = program->image;
    return program->format == FM_DSP_JOBS_HOST_FORMAT && image && image->kernel && fits(program);
}

int FM_DspJobs_providerAddress(const struct FM_DspJobsRegion *region, uint64_t physical, uint64_t *address)
{
    if (!body || (body->identity_only && physical != (uint64_t)(uintptr_t)region->storage)) return 0;
    *address = physical;
    return 1;
}

/* Puts stock's program back, a second copy after a failed first; 1 when
 * the slot then equals the backup. */
static int restore(void)
{
    int copy;
    for (copy = 0; copy < 2; ++copy) {
        ++trace.touches;
        if (!faults.restore_fails) memcpy(slot, backup, SLOT_BYTES);
        if (!memcmp(slot, backup, SLOT_BYTES)) return 1;
    }
    return 0;
}

/* The completion can no longer arrive; then the signal it may have set is
 * cleared. In the other order a completion between the two would survive. */
static void disarm(void)
{
    trace.completion_armed = false;
    trace.completion_signal = false;
}

static void release(void)
{
    trace.lock_taken = false;
}

enum FM_DspJobsStatus FM_DspJobs_providerRun(const struct FM_DspJobsProviderJob *checked, struct FM_DspJobsReport *report)
{
    const struct FM_DspJob *job = checked->job;
    const struct FM_DspProgram *program = job->program;
    const struct FM_DspJobsHostImage *image = program->image;
    struct FM_DspJobsHostCore core;
    enum FM_DspJobsHostEnd end;
    uint32_t at = 0;
    int i, completed;

    if (trace.lost) {
        report->detail = FM_DspJobsReason_LOST;
        return FM_DspJobsStatus_UNAVAILABLE;
    }
    ++trace.ram_reads;
    if (faults.stock_changed || memcmp(slot, backup, SLOT_BYTES)) {
        report->detail = FM_DspJobsReason_STOCK_CHANGED;
        return FM_DspJobsStatus_UNAVAILABLE;
    }
    ++trace.lock_polls;
    if (faults.lock_held || trace.lock_taken) return FM_DspJobsStatus_BUSY;
    trace.lock_taken = true;

    ++trace.touches;
    memset(slot, 0x5a, SLOT_BYTES);
    if (faults.start_fails) {
        restore();
        release();
        report->detail = START_STAGE_LOAD << 16;
        return FM_DspJobsStatus_START_FAILED;
    }

    memset(local, 0, sizeof local);
    core = (struct FM_DspJobsHostCore){
        .parameters = job->parameters,
        .parameter_count = job->parameter_count,
        .regions = checked->addresses,
        .region_count = job->region_count,
    };
    for (i = 0; i < job->input_count; ++i) {
        memcpy(local + at, job->inputs[i].data, job->inputs[i].bytes);
        core.inputs[i] = local + at;
        at += aligned(program->input_bytes[i]);
    }
    for (i = 0; i < job->output_count; ++i) {
        core.outputs[i] = local + at;
        at += aligned(program->output_bytes[i]);
    }
    trace.completion_signal = false;        /* cleared before the job, as stock does */
    trace.completion_armed = true;
    trace.core_idle = false;
    ++trace.touches;
    ++trace.jobs;
    end = image->kernel(&core);
    completed = end != FM_DspJobsHostEnd_NEVER && core.elapsed_ms <= job->deadline_ms;

    if (!completed) {
        /* The wait ended at the deadline. A completion arriving now, before
         * the callback is disarmed, sets the signal after the wait. */
        if (end != FM_DspJobsHostEnd_NEVER || core.late_completion) trace.completion_signal = true;
        ++trace.touches;                    /* cancel; the core held in reset; the driver idle */
        trace.core_idle = true;
        disarm();
        restore();
        if (!faults.keeps_lock_after_hang) release();
        trace.lost = true;
        report->elapsed_ms = job->deadline_ms;
        return FM_DspJobsStatus_TIMEOUT;
    }

    /* The completion set the signal. Whether the wait also cleared it is the
     * task's flag attribute, so the model leaves it set for disarm. */
    trace.completion_signal = true;
    report->elapsed_ms = core.elapsed_ms;
    for (i = 0; i < job->output_count; ++i) {
        memcpy(job->outputs[i].data, core.outputs[i], job->outputs[i].bytes);
        ++report->outputs_read;
    }
    ++trace.touches;                        /* the end steps */
    trace.core_idle = true;
    disarm();
    if (!restore()) {
        trace.lost = true;
        release();
        return FM_DspJobsStatus_LOST;
    }
    release();
    return end == FM_DspJobsHostEnd_ERROR ? FM_DspJobsStatus_ENDED_WITH_ERROR : FM_DspJobsStatus_OK;
}
