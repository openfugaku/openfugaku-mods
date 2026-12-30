/* Core-1 jobs: bounded admission, claim/cancel handshake and bounded join
 * (include/fm_core_jobs.h). Admission is the stock cpu_submit_async
 * (0x951fac) with its
 * unbounded semaphore wait (0x9c2890, timeout -1) replaced by the stock poll
 * (dispatch_poll_reserved_wait, 0x9c2800) and its failure spins replaced
 * by a refusal, so a stalled or busy core 1 never blocks the caller. */
#include "x70mod.h"
#include "../include/fm_core_jobs.h"
#include "fm_core_job_state.h"
#include "platform/cpu/cpu_worker_state.h"
#include "platform/osal/service_request.h"
#include "core1_target.h"   /* CORE1_SEMAPHORE: free core-1 worker slots; CORE1_REQUEST: job request code */

#define WORKER_SLOTS 5
#define WORKER_BYTES 0x10cu
#define WORKER_PHASE 6u         /* the stock worker's value1, as svout_apply_display_candidate passes */
/* Backstop of each wait, in polls, should the kernel tick ever stop
 * advancing (each poll reads an uncached word): never reached while the
 * tick runs. */
#define SPIN 400000000u
extern volatile unsigned int diagnostic_trace_tick_register;   /* 10 ms kernel tick */

int dispatch_poll_reserved_wait(unsigned int object);   /* 0 taken, -50 none free now */
int dispatch_signal_reserved_wait(unsigned int object);
int dispatch_enter_nested_critical(void);
void dispatch_leave_nested_critical(int saved);
unsigned int dispatch_current_task(void);
int dispatch_send_message(unsigned int channel, struct service_request *request);
void app_copy_bytes(void *destination, const void *source, unsigned int bytes);
void core1_release_worker_slot(int index);   /* stock completion 0x951b1c: frees the slot, signals the semaphore */

/* The stock worker request payload (cpu_job_requests.c). */
struct core1_payload {
    unsigned int task, value1, function;
    union cpu_worker_buffer *buffer;
    unsigned char length, reserved[3];
    void (*complete)(int);
    int index;
};
_Static_assert(sizeof(struct core1_payload) == 0x1c, "stock request payload");

static void barrier(void)
{
    __asm__ volatile("dsb" ::: "memory");
}

/* The caller whose request holds each worker slot, for the completion. */
X70_SHARED static struct FM_CoreJob *volatile slot_owner[WORKER_SLOTS];
/* Nonzero: FM_CoreJobs_submit refuses every job (include/fm_core_jobs.h). */
X70_SHARED volatile unsigned int FM_CoreJobs_refused;

/* The request's completion, on core 1 after the job function returned (or
 * on CPU0 after a failed send): the stock completion frees the slot and
 * signals the semaphore, then the caller may submit again. */
static void complete(int index)
{
    struct FM_CoreJob *c = FM_JobState_detach(&slot_owner[index]);
    core1_release_worker_slot(index);
    if (c) {
        barrier();
        c->outstanding = 0;
    }
}
FM_CORE1_CODE(complete);

unsigned int (FM_CoreJobs_submit)(struct FM_CoreJob *c, FM_CoreJobFunction function, void *payload, unsigned char length)
{
    struct service_request request;
    struct core1_payload job;
    int index, saved;
    if (FM_CoreJobs_refused)
        return 0;
    if (FM_CoreJobs_quarantined(c) || !FM_JobState_canSubmit(c, length, WORKER_BYTES))
        return 0;
    if (dispatch_poll_reserved_wait(CORE1_SEMAPHORE) != 0)
        return 0;
    saved = dispatch_enter_nested_critical();
    for (index = 0; index < WORKER_SLOTS; ++index)
        if (g_40be0744[index].core == 1 && g_40be0744[index].kind == 0)
            break;
    if (index == WORKER_SLOTS) {
        dispatch_leave_nested_critical(saved);
        (void)dispatch_signal_reserved_wait(CORE1_SEMAPHORE);
        return 0;
    }
    g_40be0744[index].kind = 1;
    dispatch_leave_nested_critical(saved);
    FM_JobState_submit(c, &slot_owner[index], payload);
    barrier();
    app_copy_bytes(&cpu_worker_buffers[index], payload, length);
    job.task = dispatch_current_task();
    g_40be0744[index].selector = job.task;
    job.value1 = WORKER_PHASE;
    job.function = (unsigned int)function;
    job.buffer = &cpu_worker_buffers[index];
    job.length = length;
    job.complete = complete;
    job.index = index;
    request.code = CORE1_REQUEST;
    request.selector = (unsigned char)job.task;
    request.channel = (unsigned char)g_40be0744[index].channel;
    request.length = sizeof job;
    request.payload = &job;
    if (dispatch_send_message(g_40be0744[index].channel, &request) != 0) {
        c->live = 0;
        complete(index);
        return 0;
    }
    return c->nonce;
}

int FM_CoreJobs_stillLive(struct FM_CoreJob *c, unsigned int nonce)
{
    barrier();
    if (FM_JobState_stillLive(c, nonce))
        return 1;
    barrier();
    return 0;
}

int FM_CoreJobs_claim(struct FM_CoreJob *c, unsigned int nonce)
{
    FM_JobState_claim(c, nonce);
    return FM_CoreJobs_stillLive(c, nonce);
}

void FM_CoreJobs_step(struct FM_CoreJob *c, unsigned int nonce)
{
    (void)nonce;
    c->progress = c->progress + 1u;
    barrier();
}

void FM_CoreJobs_finish(struct FM_CoreJob *c, unsigned int nonce)
{
    barrier();
    FM_JobState_finish(c, nonce);
    barrier();
}

__attribute__((noinline)) unsigned int FM_CoreJobs_ticks(void)
{
    return diagnostic_trace_tick_register;
}

__attribute__((noinline)) int FM_CoreJobs_wait(struct FM_CoreJob *c, unsigned int nonce, unsigned int ticks)
{
    unsigned int spin, start = FM_CoreJobs_ticks();
    for (spin = 0; spin < SPIN; ++spin) {
        if (c->done == nonce)
            return 1;
        if (FM_CoreJobs_ticks() - start >= ticks)
            break;
    }
    return c->done == nonce;
}

__attribute__((noinline)) int FM_CoreJobs_settle(struct FM_CoreJob *c, unsigned int nonce, unsigned int ticks)
{
    unsigned int spin, start = FM_CoreJobs_ticks();
    for (spin = 0; spin < SPIN; ++spin) {
        if (c->done == nonce)
            return 1;
        if (c->canceled == nonce)
            return 0;
        if (FM_CoreJobs_ticks() - start >= ticks)
            break;
    }
    return c->done == nonce ? 1 : c->canceled == nonce ? 0 : -1;
}

/* A claimed job that did not answer: core 1 may still write its storage
 * until the job function returns (the completion clears outstanding). */
static void abandon(struct FM_CoreJob *c, unsigned int nonce)
{
    FM_JobState_abandon(c, nonce, FM_CoreJobs_ticks);
    barrier();
    c->stalled = 1;
}

int FM_CoreJobs_joinWithin(struct FM_CoreJob *c, unsigned int nonce, unsigned int ticks)
{
    int answer;
    if (FM_CoreJobs_wait(c, nonce, ticks))
        return 1;
    c->live = 0;
    barrier();
    if (c->started != nonce)
        return 0;
    answer = FM_CoreJobs_settle(c, nonce, FM_CORE1_SETTLE_TICKS);
    if (answer < 0)
        abandon(c, nonce);
    return answer;
}

int FM_CoreJobs_join(struct FM_CoreJob *c, unsigned int nonce)
{
    return FM_CoreJobs_joinWithin(c, nonce, FM_CORE1_JOIN_TICKS);
}

int FM_CoreJobs_joinMoving(struct FM_CoreJob *c, unsigned int nonce, unsigned int still_ticks)
{
    unsigned int spin, seen, since;
    barrier();
    if (c->done == nonce)
        return 1;
    /* Core 1 sets started before it reads live; CPU0 clears live before it
     * reads started: at least one sees the other, so an unclaimed job is
     * canceled here and never runs. */
    c->live = 0;
    barrier();
    if (c->started != nonce)
        return 0;
    seen = c->progress;
    since = FM_CoreJobs_ticks();
    for (spin = 0; spin < SPIN; ++spin) {
        unsigned int now, count;
        if (c->done == nonce)
            return 1;
        if (c->canceled == nonce)
            return 0;        /* claimed as the cancel landed: it wrote nothing */
        /* The clock before the count: should CPU0 be preempted between the two reads, the count is the newer one,
         * so a count that moved meanwhile is seen moving, never as having stood still until `now`. */
        now = FM_CoreJobs_ticks();
        barrier();
        count = c->progress;
        if (count != seen) {
            seen = count;
            since = now;
        } else if (now - since >= still_ticks) {
            break;
        }
    }
    barrier();
    if (c->done == nonce)
        return 1;
    if (c->canceled == nonce)
        return 0;
    abandon(c, nonce);
    return -1;
}

int FM_CoreJobs_quarantined(struct FM_CoreJob *c)
{
    barrier();
    if (!c->stalled)
        return 0;
    if (c->outstanding)
        return 1;
    /* Core 1 ran the abandoned job's completion after the job function
     * returned: nothing of that job can write any more. */
    c->abandoned = 0;
    ++c->releases;
    barrier();
    c->stalled = 0;
    return 0;
}

int FM_CoreJobs_wedged(struct FM_CoreJob *c, unsigned int ticks)
{
    return FM_CoreJobs_quarantined(c) && FM_CoreJobs_ticks() - c->abandoned_at >= ticks;
}

void FM_CoreJobs_cancelQuarantine(struct FM_CoreJob *c, unsigned int nonce)
{
    c->live = 0;
    barrier();
    /* No settle wait. A job core 1 never claimed sees the cancel when it
     * claims (FM_CoreJobs_claim) and writes nothing, so later jobs may still
     * use core 1. A claimed, unfinished job may still publish later: keep
     * its private storage quarantined until its completion has run, even if
     * it acknowledges or finishes first (FM_CoreJobs_quarantined). */
    if (FM_JobState_needsQuarantine(c, nonce))
        abandon(c, nonce);
}
