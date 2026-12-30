/* Holds stock's SD card close until every save that was asked for has ended (fm_sd_card_hold.h).
 *
 * Stock's system task asks the storage task to close the SD card at a power-off (POWER switch, AUTO POWER
 * OFF, low battery) and before sleep, always through storage_request_device_reset, and goes on when that
 * request calls back. We keep the callback, let the saves end and send the same request. No task is blocked. */
#include "../../include/fm_cardio_provider.h"
#include "x70mod.h"
#include "fm_event.h"
#include "fm_work.h"

int syscont_register_mode3_callback(void (*callback)(void));
void storage_request_device_reset(void (*callback)(void));
int dispatch_elapsed_milliseconds(int start_ticks);

/* Stock's own limit for one write attempt (sdhc_write_data_pages). Counted from the last request that
 * finished, so a save that makes progress is never cut. */
#define SILENCE_LIMIT_MS 20000u
#define RECHECK_MS 50u
/* syscont_register_mode3_callback has three callers; each waits for its own callback. */
#define CLOSES 3u
#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))

enum { OPEN, CLOSING, WAITING, CLOSED };
X70_SHARED static volatile int phase;
X70_SHARED static volatile unsigned int tickets, senders, finished;
X70_SHARED static volatile int close_due, evaluating;
X70_SHARED static void (*volatile closes[CLOSES])(void);
X70_SHARED static volatile unsigned int asked, sent, answered;
X70_SHARED static unsigned int seen, quiet_since;

static void evaluate(void);
FM_WORK_DEFINE(hold_work, evaluate, FM_PHASE_MAIN);
/* FM_Work_schedule would keep the later deadline of the recheck. */
static void wake(void) { (void)FM_Work_scheduleAfter(&hold_work, 0); }

/* A mod that cannot do without the hold links against this name. */
void FM_SdCardHold_required(void) {}

int FM_CardioProvider_holdsClose(void)
{
    return phase == CLOSING || phase == WAITING;
}

/* The count is published before the phase is read, and evaluate() publishes the phase before it reads
 * the count: one of the two sees the other. */
int FM_CardioProvider_openTicket(struct FM_SdCardTicket *ticket)
{
    if (!__sync_bool_compare_and_swap(&ticket->open, 0, 1)) return 1;
    __sync_add_and_fetch(&tickets, 1);
    if (phase < WAITING) return 1;
    __sync_sub_and_fetch(&tickets, 1);
    ticket->open = 0;
    return 0;
}

void FM_CardioProvider_closeTicket(struct FM_SdCardTicket *ticket)
{
    if (!__sync_bool_compare_and_swap(&ticket->open, 1, 0)) return;
    __sync_sub_and_fetch(&tickets, 1);
    if (phase == WAITING) wake();
}

int FM_CardioExr2_admits(void)
{
    __sync_synchronize();
    return phase < WAITING || (phase == WAITING && tickets != 0);
}

void FM_CardioExr2_progress(void)
{
    __sync_add_and_fetch(&finished, 1);
}

/* Storage task: the SD card is closed. From here stock itself refuses requests until it opens the SD card
 * again after sleep, so our refusal ends. */
static void closed(void)
{
    void (*callback)(void) = closes[answered % CLOSES];
    if (__sync_add_and_fetch(&answered, 1) == asked) phase = OPEN;
    callback();
}

static void send_closes(void)
{
    if (!__sync_bool_compare_and_swap(&close_due, 1, 0)) return;
    for (;;) {
        const unsigned int next = sent;
        if (next == asked) return;
        if (__sync_bool_compare_and_swap(&sent, next, next + 1)) storage_request_device_reset(closed);
    }
}

int FM_CardioProvider_enterGate(void)
{
    __sync_add_and_fetch(&senders, 1);
    if (phase != CLOSED) return 1;
    FM_CardioProvider_leaveGate();
    return 0;
}

/* A request that was being sent when the wait ended goes first; its sender then sends stock's close. */
void FM_CardioProvider_leaveGate(void)
{
    if (__sync_sub_and_fetch(&senders, 1) == 0) send_closes();
}

static void close_now(void)
{
    phase = CLOSED;
    __sync_synchronize();
    close_due = 1;
    __sync_synchronize();
    if (senders == 0) send_closes();
}

/* System task once, then the timer task. */
static void evaluate(void)
{
    unsigned int now, returned;
    if (phase != WAITING) return;
    if (!__sync_bool_compare_and_swap(&evaluating, 0, 1)) {
        (void)FM_Work_scheduleAfter(&hold_work, RECHECK_MS);
        return;
    }
    if (phase == WAITING) {
        const int busy = FM_Cardio_busy();
        now = (unsigned int)dispatch_elapsed_milliseconds(0);
        returned = READ(finished);
        if (returned != seen) {
            seen = returned;
            quiet_since = now;
        }
        /* Without an SD card nothing that has not started can be saved. */
        if ((!busy && (tickets == 0 || !FM_Cardio_ready())) ||
            now - quiet_since >= SILENCE_LIMIT_MS)
            close_now();
        else if (FM_Work_scheduleAfter(&hold_work, RECHECK_MS) < 0)
            close_now();
    }
    __sync_lock_release(&evaluating);
}

static void job_completed(const struct FM_CardJobCompleted *event)
{
    (void)event;
    if (phase == WAITING) wake();
}
FM_ON(FM_CardJobCompleted, job_completed);

/* Stock's system task, in place of its request to close the SD card. */
static void hold_close(void (*callback)(void))
{
    closes[asked % CLOSES] = callback;
    __sync_synchronize();
    __sync_add_and_fetch(&asked, 1);
    if (phase == CLOSED) {              /* the first close is on its way: this one follows it */
        close_now();
        return;
    }
    if (phase != OPEN) return;          /* goes out with the one that waits */
    phase = CLOSING;
    __sync_synchronize();
    FM_SdCardClosing_emit();
    seen = finished;
    quiet_since = (unsigned int)dispatch_elapsed_milliseconds(0);
    phase = WAITING;
    __sync_synchronize();
    evaluate();
}
FM_HOOK_CALL(syscont_register_mode3_callback, storage_request_device_reset, 1, hold_close);
