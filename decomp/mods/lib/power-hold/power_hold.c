/* Stock timer 3 posts the auto-power-off event, and stock's UI re-arms it
 * from settings, so canceling it once is not enough: while held, it is
 * canceled every second. Giving the last hold restarts the stock schedule. */
#include "fm_power_hold.h"

#include "x70_lifetime.h"
#include "x70mod.h"

extern void FM_PowerHold__cancelTimer(void);
extern void FM_PowerHold__restartTimer(void);

/* Uncached: holds are taken and given from the UI and the timers. */
X70_SHARED static struct x70_timer hold_timer;
X70_SHARED static volatile int holds;
X70_SHARED volatile unsigned int FM_PowerHold_unbalanced;

static void hold_power_off(void)
{
    FM_PowerHold__cancelTimer();
}

/* The UI task, an OTA worker and a backup timer all take and give: one
 * caller owns the timer start/stop decisions, made from the count alone.
 * A caller that arrives while a decision runs asks for one more pass
 * instead of starting or stopping the timer itself (a take or give that
 * interleaved inside start or stop could otherwise leave a hold
 * outstanding with no periodic cancel, or restart the stock schedule
 * under a live hold). */
static int follow(void)
{
    static volatile unsigned int taken, again;
    for (;;) {
        int want, result = 0;
        if (!__sync_bool_compare_and_swap(&taken, 0, 1)) { again = 1; return 0; }
        again = 0;
        want = holds > 0;
        if (want && !hold_timer.running) {
            hold_power_off();
            if (x70_timer_start(&hold_timer, X70_TIMER_PERIODIC, 1000, hold_power_off) < 0)
                result = -1;
        }
        else if (!want && hold_timer.running) {
            (void)x70_timer_stop(&hold_timer);
            FM_PowerHold__restartTimer();
        }
        __sync_lock_release(&taken);
        if (!again)
            return result;
    }
}

int FM_PowerHold_take(void)
{
    __sync_fetch_and_add(&holds, 1);
    if (follow() == -1 && !hold_timer.running) {
        __sync_fetch_and_sub(&holds, 1);
        (void)follow();
        return -1;
    }
    return 0;
}

void FM_PowerHold_give(void)
{
    if (__sync_sub_and_fetch(&holds, 1) < 0) {
        __sync_fetch_and_add(&holds, 1);
        __sync_fetch_and_add(&FM_PowerHold_unbalanced, 1);
        return;
    }
    (void)follow();
}

void FM_PowerHold_restart(void)
{
    if (!holds) FM_PowerHold__restartTimer();
}

/* Test setup runs once at boot. The single trial owner serializes changes. */
X70_SHARED static volatile int test_held;

int FM_PowerHold_enableTest(void)
{
    if (test_held) return 0;
    if (FM_PowerHold_take()) return -1;
    test_held = 1;
    return 0;
}

int FM_PowerHold_suspendTest(void)
{
    if (!test_held) return 0;
    test_held = 0;
    FM_PowerHold_give();
    return 1;
}
