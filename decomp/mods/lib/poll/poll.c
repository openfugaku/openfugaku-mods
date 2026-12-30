/* Bounded polls: see ../../event/README.md, "No polling".
 *
 * The poll's own critical section covers its state and the work it arms, so a
 * cancel cannot clear the pending run of a poll started after it. */
#include "fm_poll.h"

#include "fm_critical_sections.h"
#include "x70_timer_clock.h"

#define MAX_DELAY_MS 0x7fffffffu
#define RUNNING 1u

static void finish(FM_Poll *poll, unsigned int generation, enum FM_PollResult result)
{
    void (*done)(enum FM_PollResult) = 0;
    FM_CriticalToken token = FM_Critical_lock(&poll->lock);
    if (__sync_bool_compare_and_swap(&poll->state, generation, generation & ~RUNNING)) {
        done = poll->done;
        x70_callback_issued();
        FM_Work_cancel(poll->work);
    }
    FM_Critical_unlock(&poll->lock, token);
    if (done) {
        done(result);
        x70_callback_returned();
    }
}

void FM_Poll_run(FM_Poll *poll)
{
    unsigned int generation, deadline, next, period, now, delay;
    FM_CriticalToken token;
    int (*predicate)(void);
    int status;
    token = FM_Critical_lock(&poll->lock);
    generation = poll->state;
    if (!(generation & RUNNING)) {
        FM_Critical_unlock(&poll->lock, token);
        return;
    }
    deadline = poll->deadline;
    next = poll->next_check;
    period = poll->period_ms;
    predicate = poll->predicate;
    FM_Critical_unlock(&poll->lock, token);

    now = FM_TimerClock_milliseconds();
    if ((int)(now - next) < 0) {
        delay = next - now;
    } else {
        if ((int)(now - deadline) >= 0) { finish(poll, generation, FM_POLL_TIMED_OUT); return; }
        if (predicate()) { finish(poll, generation, FM_POLL_DONE); return; }
        now = FM_TimerClock_milliseconds();
        if ((int)(now - deadline) >= 0) { finish(poll, generation, FM_POLL_TIMED_OUT); return; }
        delay = deadline - now;
        if (delay > period) delay = period;
    }
    /* Under the lock, a cancel either happened before this check (and the run
     * is dropped) or waits for the schedule to finish. */
    token = FM_Critical_lock(&poll->lock);
    if (poll->state != generation) {
        FM_Critical_unlock(&poll->lock, token);
        return;
    }
    poll->next_check = now + delay;
    status = FM_Work_scheduleAfter(poll->work, delay);
    FM_Critical_unlock(&poll->lock, token);
    if (status < 0)
        finish(poll, generation, FM_POLL_CANCELED);
}

int FM_Poll_start(FM_Poll *poll, int (*predicate)(void), unsigned int period_ms,
                  unsigned int deadline_ms, void (*done)(enum FM_PollResult))
{
    unsigned int now, old, generation;
    FM_CriticalToken token;
    int status;
    if (!poll || !poll->work || !predicate || !done || period_ms < 10 ||
        period_ms > MAX_DELAY_MS || deadline_ms > 60000) return -22;
    now = FM_TimerClock_milliseconds();
    token = FM_Critical_lock(&poll->lock);
    old = poll->state;
    if ((old & RUNNING) || x70_lifetime_stopping()) {
        FM_Critical_unlock(&poll->lock, token);
        return -16;
    }
    poll->predicate = predicate;
    poll->done = done;
    poll->period_ms = period_ms;
    poll->deadline = now + deadline_ms;
    poll->next_check = now + period_ms;
    generation = (old + 2u) | RUNNING;
    if (!__sync_bool_compare_and_swap(&poll->state, old, generation)) {
        FM_Critical_unlock(&poll->lock, token);
        return -16;
    }
    status = FM_Work_scheduleAfter(poll->work, period_ms);
    FM_Critical_unlock(&poll->lock, token);
    if (status < 0) finish(poll, generation, FM_POLL_CANCELED);
    return status < 0 ? status : 0;
}

void FM_Poll_cancel(FM_Poll *poll)
{
    unsigned int generation;
    FM_CriticalToken token;
    void (*done)(enum FM_PollResult) = 0;
    if (!poll) return;
    token = FM_Critical_lock(&poll->lock);
    generation = poll->state;
    if ((generation & RUNNING) &&
        __sync_bool_compare_and_swap(&poll->state, generation, generation & ~RUNNING)) {
        done = poll->done;
        x70_callback_issued();
        FM_Work_cancel(poll->work);
    }
    FM_Critical_unlock(&poll->lock, token);
    if (done) {
        done(FM_POLL_CANCELED);
        x70_callback_returned();
    }
}

static int poll_drain(void *context)
{
    FM_Poll_cancel(context);
    return 0;
}

void FM_Poll_init(FM_Poll *poll, const FM_Work *work)
{
    poll->drain.drain = poll_drain;
    poll->drain.context = poll;
    if (FM_Work_prepare() && x70_lifetime_drain_register(&poll->drain) == 0)
        poll->work = work;
}
