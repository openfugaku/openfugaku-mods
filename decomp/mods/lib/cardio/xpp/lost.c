/* Requests stock never answers: found by their silence, restarted or failed. */
#include "include/fm_cardio_xpp_state.h"

#ifdef XPP_CARDIO_REQUEST_TIMEOUT_MS
/* Requests given up as lost, jobs restarted, completion tokens presumed held by stock until power
 * off (a lost open's, or the handle of a lost read/close). The stock-busy gate ignores these token
 * words, else one lost open would keep every later job from starting; at XPP_CARDIO_MAX_LEAKS no
 * new job starts, so the mods never take more of stock's 16 tokens. storage_send_request_packet
 * 0x968534 drops the 0xccb12c status, so a request lost to a full pool or queue never calls back. */
X70_SHARED volatile unsigned int FM_cardioLost, FM_cardioRetries, FM_cardioLeaks, FM_cardioQuarantines;
/* Opens that called back status 0 with handle 0 (0x966c50 found all 16 completion tokens taken; the
 * handler still opened the file, so an fs slot and a handle mapping stay taken until power off) or
 * with a handle the open's builder did not issue. They count against XPP_CARDIO_MAX_LEAKS with the
 * leaked tokens: at the limit no new job starts. */
X70_SHARED volatile unsigned int FM_cardioZeroOpens, FM_cardioForeignOpens;
X70_SHARED static volatile int leaked[XPP_CARDIO_MAX_LEAKS];
void FM_CardioXpp_leak(int token)
{
    FM_CardioRememberToken(leaked, &FM_cardioLeaks, XPP_CARDIO_MAX_LEAKS, token);
}
int FM_CardioXpp_isLeaked(int token)
{
    return FM_CardioTokenIndex(leaked, READ(FM_cardioLeaks), token) >= 0;
}
/* A late callback brought the handle back: it is ours to close again, not leaked. */
void FM_CardioXpp_unleak(int token)
{
    FM_CardioForgetToken(leaked, &FM_cardioLeaks, token);
}
unsigned int FM_CardioXpp_lostTokens(void)
{
    return FM_cardioLeaks + FM_cardioZeroOpens;
}

/* An open that called back status 0: its handle is used only if it is the token this bank's open
 * builder issued (0x9637f4 returns 0x966c50's token, the handler reports it as the handle). Status 0
 * with handle 0 is token exhaustion; any other handle was not issued by this open. Either way no stub
 * ever sees it, the job fails, and the loss is counted (for a foreign handle, the token the builder
 * issued is recorded as leaked: no close of ours will free it; the foreign handle itself is not ours
 * to ignore in the stock gate). */
int FM_CardioProvider_openedHandle(int k, int handle)
{
    if (FM_CardioQueue_handleOk(handle, XB.token[k])) return 1;
    if (!handle) FM_cardioZeroOpens++;
    else { FM_cardioForeignOpens++; FM_CardioXpp_leak(XB.token[k]); }   /* our own token stays in stock */
    return 0;
}

/* A read whose open (or ranged seek) was lost starts again once, from its open, on a new bank (same
 * file, same buffer: no request of the old bank moves the buffer; a lost transfer is quarantined
 * instead). The old bank becomes an orphan: its late open is rejected at execution
 * (FM_CardioXpp_openExecuting), a late callback of it is dropped and an open's handle closed. 1 when restarted, 0 when it must wait (stock busy) or cannot (no free bank, a
 * callback raced in). */
static int restart_read(int old)
{
    struct FM_CardioJob *job = Q.job[old];
    char p[64];
    int k = FM_CardioQueue_free();
    if (k < 0 || FM_CardioXpp_stockGate(0, 0, 0)) return 0;
    if (!FM_CardioQueue_change(old, FM_CARDIO_BANK_RETIRE)) return 0;
    Q.abandoned[old] = 1;
    Q.since[old] = 0;
    job->generation = ++FM_cardioGeneration;
    job->status = 0;
    job->handle = 0;
    if (job->op == FM_CARDIO_READ) { job->length = 0; job->buffer[0] = 0; }
    Q.job[k] = job;
    Q.handle[k] = 0;
    Q.medium[k] = job->medium;
    Q.mount[k] = job->mount;
    Q.stream[k] = FM_CARDIO_NO_STREAM;
    Q.prefix[k] = 0;
    Q.transfer[k] = 0;
    XB.listing[k] = 0;
    Q.abandoned[k] = 0;
    Q.since[k] = 0;
    XB.retry[k] = 1;
#ifdef XPP_CARDIO_EXEC_GATE
    XB.checked[k] = 0;
    XB.exec_cancel[k] = 0;
#endif
    __sync_synchronize();
    Q.state[k] = FM_CARDIO_BANK_LIVE;
    FM_cardioRetries++;
    if (job->op == FM_CARDIO_READ) FM_CardioProvider_syncBuffer(job->buffer, job->size);
    else FM_CardioProvider_syncBuffer(job->buffer, job->length);
    FM_CardioQueue_path(job, p, 0, 1);
    FM_CardioQueue_open(k, FM_cardioOpenedRead[k], p, 0);
    return 1;
}
/* No callback for XPP_CARDIO_REQUEST_TIMEOUT_MS of media-layer quiet: the request is taken as
 * lost, once (FM_CARDIO_REQUEST_LOST marks it; its completion token stays with stock and is leaked first, so
 * the stock-busy gate of the restart does not wait on it). A read's lost close only loses the
 * close: the data is in, so the job ends with the read's status. A read's lost open or transfer
 * is restarted once (waiting while stock is busy); every other lost request (a write's, a
 * restarted read's) fails the job TIMED_OUT, which frees the queue at once instead of after
 * JOB_TIMEOUT_MS. */
void FM_CardioXpp_requestLost(int k, unsigned int t)
{
    struct FM_CardioJob *job = Q.job[k];
    int stage = XB.stage[k];
    int reading = job->op == FM_CARDIO_READ || job->op == FM_CARDIO_READ_AT;
    job->lost = 1;                      /* latched: the job may still end DONE */
    if (!(stage & FM_CARDIO_REQUEST_LOST)) {
        FM_cardioLost++;
        FM_CardioXpp_leak(stage == FM_CARDIO_REQUEST_OPEN ? XB.token[k] : Q.handle[k]);
        XB.stage[k] = stage |= FM_CARDIO_REQUEST_LOST;
    }
    stage &= ~FM_CARDIO_REQUEST_LOST;
    const int transfer = Q.transfer[k];
    const int retried = !transfer && reading && stage != FM_CARDIO_REQUEST_CLOSE && XB.retry[k];
    switch (FM_CardioLostRequestAction(stage, reading, transfer, retried)) {
    case FM_CARDIO_LOST_QUARANTINE:
        /* Stock may still move the buffer. Wait for the callback while the
         * job watchdog keeps running. */
        if (!XB.quarantine[k]) { XB.quarantine[k] = 1; FM_cardioQuarantines++; }
        break;
    case FM_CARDIO_LOST_FINISH_READ:
        if (!FM_CardioQueue_change(k, FM_CARDIO_BANK_RETIRE)) return;
        Q.abandoned[k] = 1;
        Q.since[k] = 0;
        FM_CardioQueue_publish(job, job->status);
        break;
    case FM_CARDIO_LOST_TRY_RESTART:
        if (FM_CardioQueue_free() >= 0) {
            if (!restart_read(k)) XB.quiet[k] = t;      /* stock busy: wait for it */
            break;
        }
        /* No spare bank. */
        /* fall through */
    case FM_CARDIO_LOST_EXPIRE:
        FM_CardioQueue_expire(k, FM_CARDIO_TIMED_OUT);
        break;
    }
}
#else
void FM_CardioXpp_leak(int token) { (void)token; }
void FM_CardioXpp_unleak(int token) { (void)token; }
int FM_CardioXpp_isLeaked(int token) { (void)token; return 0; }
unsigned int FM_CardioXpp_lostTokens(void) { return 0; }
int FM_CardioProvider_openedHandle(int k, int handle) { (void)k; return FM_CardioQueue_handleOk(handle, handle); }
#endif
