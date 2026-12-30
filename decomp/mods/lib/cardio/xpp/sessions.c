/* Sequential sessions: one keeps its bank and its open file between chunks,
 * while ordinary jobs run through the other three. */
#include "include/fm_cardio_xpp_state.h"

#ifdef XPP_CARDIO_SESSIONS
enum { CLOSE = 3 };             /* beside FM_CARDIO_READS and FM_CARDIO_WRITES */

unsigned int FM_CardioXpp_sessions(void)
{
    unsigned int count = 0;
    for (int k = 0; k < FM_CARDIO_BANKS; ++k) count += Q.stream[k] != FM_CARDIO_NO_STREAM;
    return count;
}

int FM_CardioXpp_sessionBank(const struct FM_CardioJob *job)
{
    for (int k = 0; k < FM_CARDIO_BANKS; ++k)
        if (Q.stream[k] && Q.job[k] == job && Q.state[k] == FM_CARDIO_BANK_PARKED) return k;
    return -1;
}

int FM_CardioXpp_sessionOwnsToken(int token)
{
    if (!token || !Q.present) return 0;
    for (int k = 0; k < FM_CARDIO_BANKS; ++k)
        if (Q.stream[k] && Q.state[k] == FM_CARDIO_BANK_PARKED && Q.mount[k] == Q.mount_epoch &&
            token == Q.handle[k] && token == XB.token[k]) return 1;
    return 0;
}

int FM_CardioProvider_streamOpen(const struct FM_CardioJob *job)
{
    return job->state == FM_CARDIO_DONE && FM_CardioXpp_sessionBank(job) >= 0;
}

int FM_CardioProvider_sessionRetained(const struct FM_CardioJob *job)
{
    for (int k = 0; k < FM_CARDIO_BANKS; ++k)
        if (Q.stream[k] && Q.job[k] == job && Q.state[k] != FM_CARDIO_BANK_FREE) return 1;
    return 0;
}

int FM_CardioProvider_canceled(int k)
{
    return XB.session_cancel[k] != 0;
}

/* Reserve existing ownership, never allocate another native token for a
 * continuation. Cleanup bypasses fresh-open budgets and quiet time: its
 * handle already belongs to this bank. Drive, medium and handle checks still
 * run on the owner immediately before the native close. */
static int take(int k, struct FM_CardioJob *job, unsigned int command, char *buffer, int length, int final,
                int cleanup, unsigned int expected_generation, int expected_kind)
{
    struct FM_CardioAdmission seen = {
        .revision = FM_CardioXpp_foreignRevision(),
        .epoch = Q.media_epoch,
        .generation = FM_cardioGeneration,
        .tick = *(const volatile unsigned int *)XPP_CARDIO_MEDIA_LAST,
    };
    int current = FM_CardioQueue_sessionCurrent(k);
    int continuing = FM_CardioXpp_continuing(seen.revision, 0);
    int unchanged;
    if (FM_cardioActive || FM_cardioHold) return -1;
    if (!cleanup && current && (FM_cardioHalted || FM_CardioXpp_stockGate(continuing, 1, 0))) return -1;
    if (!__sync_bool_compare_and_swap(&FM_cardioActive, 0, job)) return -1;
    /* A delayed producer must not resume a bank that another session now
     * owns, even if its native numeric token happens to have been reused. */
    if (Q.state[k] != FM_CARDIO_BANK_PARKED || Q.job[k] != job ||
        Q.stream[k] != expected_kind || XB.session_generation[k] != expected_generation ||
        job->generation != expected_generation || (!cleanup && FM_CardioProvider_canceled(k))) {
        (void)__sync_bool_compare_and_swap(&FM_cardioActive, job, 0);
        return -1;
    }
    XB.issuing[k] = 1;
    if (!FM_CardioQueue_change(k, FM_CARDIO_BANK_RESUME)) {
        XB.issuing[k] = 0;
        (void)__sync_bool_compare_and_swap(&FM_cardioActive, job, 0);
        return -1;
    }
    unchanged = seen.revision == FM_CardioXpp_foreignRevision() && seen.epoch == Q.media_epoch &&
        seen.generation == FM_cardioGeneration && (!continuing || FM_CardioXpp_continuing(seen.revision, 0));
    if (!cleanup && current && !unchanged) {
        Q.state[k] = FM_CARDIO_BANK_PARKED;
        XB.issuing[k] = 0;
        (void)__sync_bool_compare_and_swap(&FM_cardioActive, job, 0);
        return -1;
    }
    /* Closing existing ownership never waits for quiet time. It may preserve
     * a valid continuation grant, but must not manufacture one after foreign
     * traffic, a medium change or a competing admission invalidated it. */
    seen.continuing = current && continuing && unchanged;
    job->generation = ++FM_cardioGeneration;
    XB.session_generation[k] = job->generation;
    job->status = FM_CardioProvider_canceled(k) ? FM_CARDIO_CANCELED : 0;
    job->lost = 0;
    job->length = length;
    job->buffer = buffer;
    job->size = final;
    job->handle = Q.handle[k];
    Q.abandoned[k] = 0;
    Q.since[k] = XB.quiet[k] = 0;
    XB.stage[k] = FM_CARDIO_REQUEST_NONE;
    XB.queued_at[k] = MS() | 1u;
    FM_CardioXpp_continuationStarted(job, &seen);
    job->state = FM_CARDIO_BUSY;
    ++FM_cardioJobs;
    if (command != CLOSE) ++FM_cardioStats.session_resumes;
    {
        struct FM_CardJobStarted event = {job};
        FM_CardJobStarted_emit(&event);
    }
    __sync_synchronize();
    XB.session_pending[k] = command;
    return 0;
}

int FM_CardioProvider_resume(struct FM_CardioJob *job, char *buffer, int length, int final)
{
    const unsigned int generation = READ(job->generation);
    const int k = FM_CardioXpp_sessionBank(job), kind = k < 0 ? 0 : Q.stream[k];
    int result;
    if (k < 0) return FM_CARDIO_REFUSED;
    if (!FM_CardioWorker_enter()) {
        /* Closed admission triggers the owner's automatic session cleanup. */
        if (!length) FM_CardioWorker_wake();
        return FM_CARDIO_REFUSED;
    }
    result = take(k, job, length ? (unsigned int)kind : CLOSE, buffer, length, final, !length, generation, kind);
    FM_CardioWorker_leave();
    if (!result) FM_CardioWorker_wake();
    return result;
}

void FM_CardioXpp_sessionDrain(void)
{
    for (int k = 0; k < FM_CARDIO_BANKS; ++k) {
        const int kind = Q.stream[k];
        unsigned int command;
        struct FM_CardioJob *job;
        int refused, handle;
        if (!kind) continue;
        if (Q.state[k] == FM_CARDIO_BANK_PARKED &&
            (FM_CardioProvider_canceled(k) || FM_CardioWorker_closing() || FM_cardioHalted || !FM_CardioQueue_sessionCurrent(k))) {
            job = Q.job[k];
            (void)take(k, job, CLOSE, 0, 0, 1, 1, XB.session_generation[k], kind);
        }
        command = XB.session_pending[k];
        if (!command) continue;
        __sync_synchronize();
        XB.session_pending[k] = 0;
        job = FM_CardioQueue_claim(k);
        if (!job) {
            XB.issuing[k] = 0;
            FM_CardioQueue_closeLate(k, Q.handle[k], kind == FM_CARDIO_WRITES);
            continue;
        }
        handle = Q.handle[k];
        if (command == CLOSE) {
            refused = FM_CardioQueue_close(k, kind == FM_CARDIO_WRITES ? FM_cardioClosedWrite[k] : FM_cardioClosedRead[k],
                                           handle, kind == FM_CARDIO_WRITES ? (int)job->offset : FM_CARDIO_CLOSE_PLAIN);
        } else {
            FM_CardioProvider_syncBuffer(job->buffer, job->length);
            refused = command == FM_CARDIO_WRITES ?
                FM_CardioQueue_write(k, FM_cardioWrote[k], handle, job->length, job->buffer) :
                FM_CardioQueue_read(k, FM_cardioReadRange[k], handle, job->length, job->buffer);
        }
        XB.issuing[k] = 0;
        if (refused) FM_CardioQueue_refuse(k, job, refused);
    }
}
#else
unsigned int FM_CardioXpp_sessions(void) { return 0; }
int FM_CardioXpp_sessionBank(const struct FM_CardioJob *job) { (void)job; return -1; }
int FM_CardioXpp_sessionOwnsToken(int token) { (void)token; return 0; }
#ifdef XPP_CARDIO_READ_STREAM
/* Read-only targets without the owned worker keep the handle in the job.
 * Every chunk takes a fresh bank; the bank's mount survives late callbacks. */
int FM_CardioProvider_streamOpen(const struct FM_CardioJob *job)
{
    return job->op == FM_CARDIO_STREAM_READ && FM_CardioStream_open(job);
}
int FM_CardioProvider_sessionRetained(const struct FM_CardioJob *job)
{
    if (job->op != FM_CARDIO_STREAM_READ) return 0;
    if (job->state == FM_CARDIO_BUSY || FM_CardioStream_open(job)) return 1;
    /* A failed job's late transfer or close still owns its bank and buffer. */
    for (int k = 0; k < FM_CARDIO_BANKS; ++k)
        if (Q.stream[k] == FM_CARDIO_READS && Q.job[k] == job && Q.state[k] != FM_CARDIO_BANK_FREE)
            return 1;
    return 0;
}
int FM_CardioProvider_resume(struct FM_CardioJob *job, char *buffer, int length, int final)
{
    return FM_CardioStream_resume(job, buffer, length, final);
}
#else
int FM_CardioProvider_streamOpen(const struct FM_CardioJob *job) { (void)job; return 0; }
int FM_CardioProvider_sessionRetained(const struct FM_CardioJob *job) { (void)job; return 0; }
int FM_CardioProvider_resume(struct FM_CardioJob *job, char *buffer, int length, int final)
{ (void)job; (void)buffer; (void)length; (void)final; return FM_CARDIO_UNSUPPORTED; }
#endif
int FM_CardioProvider_canceled(int k) { (void)k; return 0; }
#endif
