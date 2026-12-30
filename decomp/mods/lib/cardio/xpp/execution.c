#include "include/fm_cardio_xpp_state.h"

/* Every lib/cardio open is decided again when stock runs it (XPP_CARDIO_EXEC_GATE, exec-gate/). */
#ifdef XPP_CARDIO_EXEC_GATE
X70_SHARED volatile unsigned int FM_cardioExecChecks, FM_cardioExecCancels;
/* Opens without a check seen, rejected, resubmitted. */
X70_SHARED volatile unsigned int FM_cardioExecOpens, FM_cardioExecRefusals, FM_cardioReopens;

/* An open the default execution gate rejected (stock failed it before fs_open: no folder, no entry, nothing
 * truncated, token back): submitted again, unchanged, from the polling task once recorded steps
 * run again (the shot window is over). The job waits meanwhile (no request in flight, no job timeout: paused). A job its
 * caller abandoned meanwhile is dropped here, and its bank released. */
static void reopen_run(int k, int writing, int unused)
{
    struct FM_CardioJob *job = FM_CardioQueue_claim(k);
    char p[64];
    (void)unused;
    if (!job) { FM_CardioQueue_drop(k); return; }
    if (writing && FM_CardioQueue_refuseWrite(job)) return;
    FM_cardioReopens++;
    FM_CardioQueue_path(job, p, 0, 1);
    FM_CardioQueue_open(k, writing ? FM_cardioOpenedWrite[k] : FM_cardioOpenedRead[k], p, writing ? job->open_mode : 0);
}

/* Rejected at its execution, stock failed the open without touching the SD card. A success here would mean
 * stock ran it anyway; the file is then open, and the job goes on to its close. */
int FM_CardioProvider_openRejected(int k, struct FM_CardioJob *job, int status, int writing)
{
    const int why = XB.exec_cancel[k];
    if (!why) return 0;
    XB.exec_cancel[k] = 0;
    if (status == 0) return 0;
    if (why == EXEC_CANCEL_FINAL || (writing && XB.checked[k])) {
        FM_CardioQueue_finish(job, FM_CARDIO_CANCELED);
        return 1;
    }
    /* The default gate: the same open again after the shot window. */
    x70_callback_issued();
    FM_CardioXpp_deliver(k, reopen_run, writing, 0);
    FM_CardioQueue_unclaim(k);
    return 1;
}

void FM_CardioProvider_checkOpen(int k, int checked)
{
    XB.checked[k] = checked;
    __sync_synchronize();
}

/* A checked write's open is asked about through its proceed, every other one through the default gate
 * (FM_CardioXpp_quietNow).
 * The open export only queues the request (x100f 0x9637f4 with wait 0: mediamsg forwards it, the media task runs
 * it later), so a capture, OFF or stock SD card work that starts after the submission would otherwise meet a create
 * (or a truncation) the calling task can no longer stop. cardio/exec-gate calls this on the media task when that
 * task dequeues an open (before its handler reads the path): a refusal makes stock reject the request before
 * it touches the SD card, and the job ends CANCELED. An abandoned or watchdog-failed checked
 * write's open is rejected too (its bank is no longer LIVE): nobody would write or close it. Media task: proceed
 * runs with job->executing 1 and must only read memory (fm_cardio.h). */
int FM_CardioXpp_openExecuting(const void *callback)
{
    struct FM_CardioJob *job;
    int k, state, ok = 0;
    for (k = 0; k < FM_CARDIO_BANKS && (const void *)FM_cardioOpenedWrite[k] != callback && (const void *)FM_cardioOpenedRead[k] != callback; k++) {}
    if (k == FM_CARDIO_BANKS) return 1;           /* not lib/cardio's open */
    job = Q.job[k];
    state = Q.state[k];
#ifdef XPP_CARDIO_WORKER
    /* A removal or abandonment can occur while stock allocates or queues
     * even an unchecked write. Refuse it at media execution as well. */
    if (((const void *)FM_cardioOpenedWrite[k] == callback && FM_CardioQueue_writeRefusal(k)) ||
        Q.mount[k] != Q.mount_epoch || Q.abandoned[k] || !FM_CardioBankOwnsJob(state))
        goto reject;
#endif
    if (XB.checked[k] && (const void *)FM_cardioOpenedWrite[k] == callback) {
        FM_cardioExecChecks++;
        if ((state == FM_CARDIO_BANK_LIVE
#ifdef XPP_CARDIO_WORKER
             || state == FM_CARDIO_BANK_RUNNING
#endif
             ) && job && job->proceed) {
            job->executing = 1;
            __sync_synchronize();
            ok = job->proceed(job);
            job->executing = 0;
        }
        if (!ok) FM_cardioExecCancels++;
    } else {
        /* Every other lib/cardio open: its job must still be live (an abandoned, timed-out or restarted job's
         * open has nobody to read, write or close it) and no shot may be on. */
        FM_cardioExecOpens++;
        ok = FM_CardioBankOwnsJob(state) && job && FM_CardioXpp_quietNow();
        if (!ok) FM_cardioExecRefusals++;
    }
    if (ok) return 1;
    XB.exec_cancel[k] = EXEC_CANCEL_RETRY;
    __sync_synchronize();
    return 0;
#ifdef XPP_CARDIO_WORKER
reject:
    XB.exec_cancel[k] = EXEC_CANCEL_FINAL;
    __sync_synchronize();
    return 0;
#endif
}
#else
int FM_CardioProvider_openRejected(int k, struct FM_CardioJob *job, int status, int writing)
{ (void)k; (void)job; (void)status; (void)writing; return 0; }
void FM_CardioProvider_checkOpen(int k, int checked) { (void)k; (void)checked; }
#endif
