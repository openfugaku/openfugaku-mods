/* The queue: one job at a time, its bank of callbacks, abandonment and the
 * watchdog (include/fm_cardio_provider.h). */
#include "include/fm_cardio_provider.h"

#define Q FM_cardioQueue

FM_EVENT_DEFINE(FM_CardJobStarted);
FM_EVENT_DEFINE(FM_CardJobCompleted);

int FM_CardioQueue_change(int bank, enum FM_CardioBankEvent event)
{
    const struct FM_CardioBankChange change = FM_CardioBankTransition(event);
    return __sync_bool_compare_and_swap(&Q.state[bank], change.before, change.after);
}

int FM_CardioQueue_bank(const struct FM_CardioJob *job)
{
    int k;
    for (k = 0; k < FM_CARDIO_BANKS; k++) {
        const int state = Q.state[k];
        if (Q.job[k] == job && FM_CardioBankOwnsJob(state))
            return k;
    }
    return -1;
}

/* The next free bank after the last job's: a late callback of a recent job
 * never finds its bank reused while it is still reserved. */
int FM_CardioQueue_free(void)
{
    return FM_CardioBankAvailable(Q.state, &FM_cardioGeneration);
}

/* A bank whose callback runs claimed its job before an abandon could, and may
 * yet issue the next transfer from the job's buffer. */
int FM_Cardio_transferPending(void)
{
    int k;
    for (k = 0; k < FM_CARDIO_BANKS; k++)
        if (Q.state[k] == FM_CARDIO_BANK_RUNNING || Q.transfer[k])
            return 1;
    return 0;
}

void FM_CardioQueue_released(void)
{
    struct FM_CardJobCompleted event = {0};
    FM_CardJobCompleted_emit(&event);
}

/* The request may return while an abandon still clears the active job. Reserve
 * the bank until both sides are done, then emit exactly once. */
static void notify_release(int k)
{
    if (Q.release_notice[k] && FM_cardioActive != Q.job[k] &&
        __sync_bool_compare_and_swap(&Q.release_notice[k], 1, 0)) {
        Q.state[k] = FM_CARDIO_BANK_FREE;
        FM_CardioQueue_released();
    }
}

void FM_CardioQueue_returned(int k)
{
    FM_CardioProvider_returned(k, 0);
    Q.transfer[k] = 0;
}

static void release_bank(int k)
{
    Q.handle[k] = 0;
    Q.prefix[k] = 0;
    Q.stream[k] = FM_CARDIO_NO_STREAM;
    FM_CardioProvider_released(k);
    FM_CardioQueue_returned(k);
    __sync_synchronize();
    if (__sync_bool_compare_and_swap(&FM_cardioHold, k + 1, 0)) {
        Q.release_notice[k] = 1;
        __sync_synchronize();
        notify_release(k);
    } else {
        Q.state[k] = FM_CARDIO_BANK_FREE;
    }
}

/* Published after the queue is free: a consumer that sees DONE may start its
 * next job at once, on another task. FM_cardioPublishing covers the gap for the
 * boot pump, which must not step a loader that would see its job still busy. */
void FM_CardioQueue_publish(struct FM_CardioJob *job, int status)
{
    struct FM_CardJobCompleted event = {
        .job = job,
        .state = status == 0 ? FM_CARDIO_DONE : FM_CARDIO_FAILED,
        .status = status,
        .generation = job->generation,
    };
    job->status = status;
    FM_cardioPublishing = 1;
    __sync_synchronize();
    (void)__sync_bool_compare_and_swap(&FM_cardioActive, job, 0);
    __sync_synchronize();
    job->state = event.state;
    __sync_synchronize();
    FM_cardioPublishing = 0;
    FM_CardJobCompleted_emit(&event);
}

struct FM_CardioJob *FM_CardioQueue_claim(int k)
{
    if (!FM_CardioQueue_change(k, FM_CARDIO_BANK_CLAIM))
        return 0;
    Q.since[k] = 0;
    FM_CardioProvider_returned(k, 1);
    Q.transfer[k] = 0;
    return Q.job[k];
}

void FM_CardioQueue_unclaim(int k)
{
    if (FM_CardioQueue_change(k, FM_CARDIO_BANK_CONTINUE) && Q.abandoned[k])
        (void)FM_CardioQueue_change(k, FM_CARDIO_BANK_RETIRE);
}

void FM_CardioQueue_drop(int k)
{
    FM_cardioStale++;
    FM_CardioQueue_returned(k);
    Q.prefix[k] = 0;
    FM_CardioProvider_logTurn(FM_CARDIO_TURN_LATE, (unsigned int)k);
    if (Q.state[k] == FM_CARDIO_BANK_ORPHAN)
        release_bank(k);
}

int FM_CardioQueue_isOrphan(int k)
{
    return Q.state[k] == FM_CARDIO_BANK_ORPHAN;
}

void FM_CardioQueue_scansOn(int k)
{
    FM_cardioStale++;
    Q.since[k] = 0;
}

static int is_listing(int op)
{
    return op == FM_CARDIO_LIST || op == FM_CARDIO_LIST_FOLDERS;
}

static int is_writing(int op)
{
    return op == FM_CARDIO_WRITE || op == FM_CARDIO_WRITE_AT || op == FM_CARDIO_STREAM_WRITE;
}

/* Changes the SD card: bound to the medium its caller names. */
int FM_CardioQueue_changesMedium(int op)
{
    return is_writing(op) || op == FM_CARDIO_DELETE || op == FM_CARDIO_READ_ONLY;
}

static int replaced(FM_CardioMedium medium)
{
    return medium != FM_CardioEpochMedium(Q.media_epoch);
}

static int write_refusal(FM_CardioMedium medium, unsigned int mount)
{
    if (replaced(medium)) return FM_CARDIO_WRITES_REFUSED;
    return mount != Q.mount_epoch ? FM_CARDIO_INTERRUPTED : 0;
}

int FM_CardioQueue_writeRefusal(int bank)
{
    return write_refusal(Q.medium[bank], Q.mount[bank]);
}

int FM_CardioQueue_activeWriteRefusal(void)
{
    struct FM_CardioJob *job = FM_cardioActive;
    const int k = job ? FM_CardioQueue_bank(job) : -1;
    return k >= 0 && FM_CardioQueue_changesMedium(job->op) ? FM_CardioQueue_writeRefusal(k) : 0;
}

/* Whatever stock answered: the SD card or its storage session went away. */
static int ended_status(const struct FM_CardioJob *job, int status)
{
    if (!status) return 0;
    if (FM_CardioQueue_changesMedium(job->op)) {
        const int refusal = write_refusal(job->medium, job->mount);
        return refusal ? refusal : status;
    }
    if (job->mount == Q.mount_epoch) return status;
    if (status == FM_CARDIO_MEDIUM_CHANGED) return replaced(job->medium) ? status : FM_CARDIO_INTERRUPTED;
    /* Not an answer about the file. */
    return status > 0 || status == FM_CARDIO_NO_DRIVE ? FM_CARDIO_INTERRUPTED : status;
}

int FM_CardioQueue_refuseWrite(struct FM_CardioJob *job)
{
    int refusal;
    (void)FM_Cardio_ready();
    refusal = write_refusal(job->medium, job->mount);
    if (!refusal) return 0;
    /* An open handle is not closed: a close can flush onto another SD card, and
     * the handle ended with its storage session. */
    FM_CardioQueue_finish(job, refusal);
    return 1;
}

void FM_CardioQueue_finish(struct FM_CardioJob *job, int status)
{
    const int k = FM_CardioQueue_bank(job);
    status = ended_status(job, status);
    const int parked = FM_CardioProvider_parks(k, job, status);
    if (k >= 0 && Q.abandoned[k]) {
        /* Its caller already has FAILED; the chain of requests has ended. */
        release_bank(k);
        return;
    }
    FM_CardioProvider_logEnded(job, status, is_listing(job->op) ? (unsigned int)job->count :
                               is_writing(job->op) ? Q.written : (unsigned int)job->length);
    if (k >= 0 && !parked)
        release_bank(k);
    FM_CardioQueue_publish(job, status);
}

void FM_CardioQueue_expire(int k, int status)
{
    struct FM_CardioJob *job = Q.job[k];
    if (!FM_CardioQueue_change(k, FM_CARDIO_BANK_RETIRE))
        return;
    Q.abandoned[k] = 1;
    Q.since[k] = 0;
    /* Its transfer may still move the buffer: only that request's callback
     * proves that stock let go, so nobody reuses the buffer meanwhile. */
    if (FM_CardioProvider_holdsTransfer(k))
        FM_cardioHold = k + 1;
    if (status == FM_CARDIO_TIMED_OUT) {
        FM_cardioTimeouts++;
        FM_CardioProvider_logTurn(FM_CARDIO_TURN_TIMED_OUT, job->generation);
    }
    FM_CardioProvider_logEnded(job, status, (unsigned int)job->length);
    FM_CardioQueue_publish(job, status);
}

/* Runs whenever someone asks about the SD card or the queue; reads the clock
 * only while a bank is watched. A live job without a callback for 40 s fails.
 * An abandoned one keeps the queue until its late callback, or for 10 s. Its
 * bank stays reserved for 120 s, after which stock is taken never to answer. */
void FM_CardioQueue_watch(void)
{
    unsigned int now;
    int k, watched = 0, released = 0;
    if (!FM_CardioProvider_watches())
        return;
    for (k = 0; k < FM_CARDIO_BANKS; k++)
        if (FM_CardioBankIsWatched(Q.state[k]))
            watched = 1;
    if (!watched || __sync_lock_test_and_set(&Q.watching, 1))
        return;
    now = FM_CardioProvider_milliseconds() | 1;
    for (k = 0; k < FM_CARDIO_BANKS; k++) {
        const int state = Q.state[k];
        unsigned int since;
        if (!FM_CardioBankIsWatched(state) || FM_CardioProvider_watch(k, state, now))
            continue;
        since = Q.since[k];
        if (!since) {
            (void)__sync_bool_compare_and_swap(&Q.since[k], 0, now);
        } else if (state == FM_CARDIO_BANK_LIVE) {
            if (FM_CardioDeadlineReached(now, since, FM_CARDIO_JOB_TIMEOUT_MS))
                FM_CardioQueue_expire(k, FM_CARDIO_TIMED_OUT);
        } else if (FM_cardioHold == k + 1) {
            if (!FM_CardioProvider_holdsTransfer(k) &&
                FM_CardioDeadlineReached(now, since, FM_CARDIO_HOLD_TIMEOUT_MS) &&
                __sync_bool_compare_and_swap(&FM_cardioHold, k + 1, 0)) {
                FM_CardioProvider_logTurn(FM_CARDIO_TURN_HOLD_ENDED, (unsigned int)k);
                released = 1;
            }
        } else if (FM_CardioDeadlineReached(now, since, FM_CARDIO_ORPHAN_TIMEOUT_MS) &&
                   FM_CardioProvider_mayFree(k) && !Q.transfer[k] && !Q.prefix[k] &&
                   FM_CardioQueue_change(k, FM_CARDIO_BANK_REAP)) {
            FM_CardioProvider_logTurn(FM_CARDIO_TURN_BANK_FREED, (unsigned int)k);
        }
    }
    __sync_lock_release(&Q.watching);
    if (released)
        FM_CardioQueue_released();
}

int FM_Cardio_prepare(void)
{
    return FM_CardioProvider_prepare();
}

int FM_Cardio_ready(void)
{
    const int present = FM_CardioQueue_look();
    FM_CardioProvider_poll();
    FM_CardioQueue_watch();
    return present;
}

int FM_Cardio_busy(void)
{
    FM_CardioProvider_poll();
    FM_CardioQueue_watch();
    return FM_cardioActive != 0 || FM_cardioHold != 0 || FM_CardioProvider_blocked();
}

void FM_Cardio_abandon(struct FM_CardioJob *job)
{
    const int k = FM_CardioQueue_bank(job);
    FM_CardioProvider_abandoning(k, job);
    if (job->op == FM_CARDIO_STREAM_WRITE || job->op == FM_CARDIO_STREAM_READ) {
        /* A running callback may be about to park the session. Only a live
         * request is retired here; an open session is closed as any other. */
        if (k >= 0 && FM_cardioActive == job)
            FM_CardioQueue_expire(k, FM_CARDIO_REFUSED);
        return;
    }
    if (k >= 0 && FM_cardioActive == job) {
        FM_CardioProvider_logEnded(job, FM_CARDIO_REFUSED, (unsigned int)job->length);
        Q.abandoned[k] = 1;
        Q.since[k] = 0;
        /* Stock may still fill or read the buffer: keep the queue until the
         * request returns. Without a watchdog nothing would end that. */
        if (FM_Cardio_supports(FM_CARDIO_WATCHDOG))
            FM_cardioHold = k + 1;
        /* Running: the callback in progress makes it an orphan, or ends it. */
        (void)FM_CardioQueue_change(k, FM_CARDIO_BANK_RETIRE);
        if (Q.state[k] == FM_CARDIO_BANK_FREE &&
            __sync_bool_compare_and_swap(&FM_cardioHold, k + 1, 0)) {
            Q.state[k] = FM_CARDIO_BANK_ORPHAN;
            Q.release_notice[k] = 1;
        }
    }
    job->state = FM_CARDIO_FAILED;
    job->status = FM_CARDIO_REFUSED;
    if (__sync_bool_compare_and_swap(&FM_cardioActive, job, 0)) {
        struct FM_CardJobCompleted event = {
            job, FM_CARDIO_FAILED, FM_CARDIO_REFUSED, job->generation
        };
        FM_CardJobCompleted_emit(&event);
        if (k >= 0)
            notify_release(k);
    }
}

void FM_CardioQueue_path(const struct FM_CardioJob *job, char *out, int levels, int with_name)
{
    FM_CardioJobPath(out, job->folder, job->name, levels, with_name);
    out[0] = FM_CardioProvider_drive();
}

/* Stock's directory request takes the first component in 32 bytes; its parser
 * and the open request accept at most 47. */
static int path_fits(const char *folder, const char *name)
{
    const char *first = folder;
    while (*first && *first != '\\') ++first;
    return first - folder + 3 < 32 && strlen(folder) + 3 < 48 &&
        (!name || strlen(folder) + 4 + strlen(name) < 48);
}

static int begin(struct FM_CardioJob *job, int op, FM_CardioMedium medium, const char *folder, const char *name,
                 int resumed)
{
    struct FM_CardioAdmission seen = {0};
    unsigned int mount;
    int k;
    if (!path_fits(folder, name) || (!resumed && FM_CardioProvider_streamOpen(job)) || FM_Cardio_busy() ||
        !FM_CardioProvider_admit(job, op, &seen))
        return FM_CARDIO_REFUSED;
    if (FM_CardioQueue_changesMedium(op) && !medium) return FM_CARDIO_REFUSED;
    /* Before the check: a session that ends after it cuts this job off. */
    mount = Q.mount_epoch;
    if (!FM_Cardio_ready()) {
        /* The answer for a medium that is gone needs no SD card; a session ends without one. */
        if (!resumed && !FM_CardioProvider_inspects(job) && !(FM_CardioQueue_changesMedium(op) && replaced(medium)))
            return FM_CARDIO_REFUSED;
        mount = Q.mount_epoch;
    }
    if (!FM_CardioCopyName(job->folder, sizeof job->folder, folder) ||
        !FM_CardioCopyName(job->name, sizeof job->name, name ? name : ""))
        return FM_CARDIO_REFUSED;
    if (!__sync_bool_compare_and_swap(&FM_cardioActive, 0, job))
        return FM_CARDIO_REFUSED;
    k = FM_CardioProvider_confirm(job, op, &seen) ? FM_CardioQueue_free() : -1;
    if (k < 0) {
        (void)__sync_bool_compare_and_swap(&FM_cardioActive, job, 0);
        return FM_CARDIO_REFUSED;
    }
    FM_cardioJobs++;
    job->generation = ++FM_cardioGeneration;
    if (!job->generation)
        job->generation = ++FM_cardioGeneration;
    {
        struct FM_CardJobStarted event = { job };
        FM_CardJobStarted_emit(&event);
    }
    job->op = op;
    job->status = 0;
    job->step = 0;
    job->handle = 0;
    job->length = 0;
    job->count = 0;
    job->seen = 0;
    job->offset = 0;
    job->proceed = 0;
    job->previous = 0;
    job->closing = 0;
    job->lost = 0;
    job->executing = 0;
    if (!resumed) {
        job->medium = medium ? medium : FM_CardioEpochMedium(Q.media_epoch);
        job->mount = mount;
    }
    job->state = FM_CARDIO_BUSY;
    Q.written = 0;
    Q.refused_writes = FM_CardioProvider_refusedWrites();
    Q.write_pass = 0;
    Q.job[k] = job;
    Q.handle[k] = 0;
    Q.medium[k] = job->medium;
    Q.mount[k] = job->mount;
    Q.stream[k] = op == FM_CARDIO_STREAM_WRITE ? FM_CARDIO_WRITES :
        op == FM_CARDIO_STREAM_READ ? FM_CARDIO_READS : FM_CARDIO_NO_STREAM;
    Q.abandoned[k] = 0;
    Q.prefix[k] = 0;
    Q.since[k] = 0;
    Q.transfer[k] = 0;
    FM_CardioProvider_began(k, job, &seen);
    __sync_synchronize();
    Q.state[k] = FM_CARDIO_BANK_LIVE;
    FM_CardioProvider_logStarted(job);
    return k;
}

int FM_CardioQueue_begin(struct FM_CardioJob *job, int op, FM_CardioMedium medium, const char *folder,
                         const char *name)
{
    return begin(job, op, medium, folder, name, 0);
}

int FM_CardioQueue_beginResumed(struct FM_CardioJob *job)
{
    return begin(job, job->op, job->medium, job->folder, job->name, 1);
}
