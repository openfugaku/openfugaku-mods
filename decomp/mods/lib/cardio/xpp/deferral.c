#include "include/fm_cardio_xpp_state.h"

#ifdef XPP_CARDIO_TASK_ISSUE
/* Target switch (x100f-212.h XPP_CARDIO_TASK_ISSUE): a callback (media task) only records its
 * arguments in its bank; FM_CardioXpp_runRecorded runs the step, and so issues the chain's next request,
 * from the task that polls lib/cardio, or the owned worker. One request per bank is in flight, so one slot
 * per bank holds its answer. The outstanding-callback count (x70_lifetime.h) stays raised until the step
 * has run. A request is never issued from the callback itself. */
X70_SHARED static volatile int step_lock;
X70_SHARED volatile unsigned int FM_cardioDeferred, FM_cardioDeferredOverlap, FM_cardioDeferredDropped;
/* A second callback of a bank before its first was run (only possible once an orphaned bank has
 * been freed and reused while its old request was still queued in stock): kept here, run after
 * the bank's slot. Only if this is full too does the body run on the media task, counted. */
X70_SHARED static FM_CardioDeferredBody volatile overflow_body[FM_CARDIO_DEFERRED_OVERFLOW];
X70_SHARED static volatile int overflow_bank[FM_CARDIO_DEFERRED_OVERFLOW], overflow_a[FM_CARDIO_DEFERRED_OVERFLOW], overflow_b[FM_CARDIO_DEFERRED_OVERFLOW];
void FM_CardioXpp_deliver(int bank, FM_CardioDeferredBody body, int a, int b)
{
    /* Claim the slot (as CLAIMED) before writing its fields: the drain
     * skips a claimed slot until the body lands, and no other defer can
     * take the same slot meanwhile. */
    const int slot = FM_CardioDeferredClaim(&XB.deferred[bank], overflow_body);
    if (slot != FM_CARDIO_DEFERRED_PRIMARY) {
        FM_cardioDeferredOverlap++;
        if (slot >= 0) {
            overflow_bank[slot] = bank;
            overflow_a[slot] = a;
            overflow_b[slot] = b;
            __sync_synchronize();
            overflow_body[slot] = body;
#ifdef XPP_CARDIO_WORKER
            FM_CardioWorker_wake();
#endif
            return;
        }
        /* Never expected (five callbacks of one bank waiting). Running the body here would issue
         * its next request from the media task (storage rule S2: never), so it is
         * dropped and counted; the bank's request clock then ends the job (lost request). */
        FM_cardioDeferredDropped++;
        (void)body; (void)a; (void)b;
        x70_callback_returned();
        return;
    }
    XB.deferred_a[bank] = a;
    XB.deferred_b[bank] = b;
    __sync_synchronize();
    XB.deferred[bank] = body;
    FM_cardioDeferred++;
#ifdef XPP_CARDIO_WORKER
    FM_CardioWorker_wake();
#endif
}
int FM_CardioXpp_recordedWaiting(void)
{
    int k;
    for (k = 0; k < FM_CARDIO_BANKS; k++)
        if (XB.deferred[k]) return 1;
    for (k = 0; k < FM_CARDIO_DEFERRED_OVERFLOW; k++)
        if (READ(overflow_body[k])) return 1;
    return 0;
}
void FM_CardioXpp_runRecorded(void)
{
    int k;
#ifdef XPP_CARDIO_WORKER
    if (!FM_CardioWorker_owner()) {
        if (FM_CardioXpp_recordedWaiting() || FM_CardioXpp_queued()) FM_CardioWorker_wake();
        return;
    }
#endif
    /* No SD request of ours from S1 until CAMERA_READY + the quiet time. A chain that
     * began before S1 pauses between its requests (its file stays open) and goes on after the window. */
    if (FM_CardioXpp_shotHoldsIssue())
        return;
    if (__sync_lock_test_and_set(&step_lock, 1))
        return;
    for (k = 0; k < FM_CARDIO_BANKS; k++) {
        FM_CardioDeferredBody body = XB.deferred[k];
        int a, b;
        if (!body || body == FM_CARDIO_DEFERRED_CLAIMED || ISSUING(k)) continue;
        __sync_synchronize();
        a = XB.deferred_a[k];
        b = XB.deferred_b[k];
        __sync_synchronize();
        XB.deferred[k] = 0;
        __sync_synchronize();
        body(k, a, b);
        x70_callback_returned();
    }
    for (k = 0; k < FM_CARDIO_DEFERRED_OVERFLOW; k++) {
        FM_CardioDeferredBody body = overflow_body[k];
        int bank, a, b;
        if (!body || body == FM_CARDIO_DEFERRED_CLAIMED ||
            XB.deferred[overflow_bank[k]] || ISSUING(overflow_bank[k])) continue;
        __sync_synchronize();
        bank = overflow_bank[k];
        a = overflow_a[k];
        b = overflow_b[k];
        __sync_synchronize();
        overflow_body[k] = 0;
        __sync_synchronize();
        body(bank, a, b);
        x70_callback_returned();
    }
    __sync_lock_release(&step_lock);
}
/* Held by the shot window, or an open waiting to be submitted again. */
int FM_CardioXpp_paused(int k)
{
    return FM_CardioDeferredWaiting(XB.deferred[k], overflow_body, overflow_bank, k);
}
#else
void FM_CardioXpp_deliver(int bank, FM_CardioDeferredBody body, int a, int b)
{
    body(bank, a, b);
    x70_callback_returned();
}
void FM_CardioXpp_runRecorded(void) {}
int FM_CardioXpp_recordedWaiting(void) { return 0; }
int FM_CardioXpp_paused(int k) { (void)k; return 0; }
#endif
