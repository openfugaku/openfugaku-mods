/* Stock software timers that TEARDOWN stops (x70_lifetime.h). A timer keeps
 * one registry entry for its whole life; restarting reuses it. Stopping a
 * one-shot timer that already fired is harmless: the stock cancel finds no
 * slot with that (never reused) handle.
 *
 * Two bodies have two different stock timers: X70's ui_sys_start_timer takes
 * an id, while X-T20 2.11's software timer takes an explicit periodic flag
 * (0 = one-shot, nonzero = repeat) and writes its own handle. The X-T20 UI
 * wrapper 0x148a684 is a slot table owned by the UI layer, not this API. */
#include "x70mod.h"
#include "xpp_stock_entry.h"
#ifndef A7_CARD_TARGET
#include "api.h"
extern int ui_sys_start_timer(int id, int ms, void (*callback)(void), int *handle);
#endif
#include "x70_lifetime.h"
/* X70_TIMER_ONESHOT is X70's own stock id. Bodies whose stock runs another id
 * once (0x10e on X-T1, X-Q1 and X-Q2) build timer_oneshot_10e.c, which defines this
 * symbol; passing 0x10f there would start a repeating timer. */
extern const unsigned int x70_ui_timer_oneshot_id __attribute__((weak));
#define STOCK_TIMER_ID(id) ((id) == X70_TIMER_ONESHOT && &x70_ui_timer_oneshot_id != 0 ? x70_ui_timer_oneshot_id : (id))

#ifdef A7_CARD_TARGET
/* Stock software timer (target symbol software_timer_start/cancel). */
int software_timer_start(int ms, int periodic, void (*callback)(void), unsigned int *handle);
int software_timer_cancel(unsigned int handle);
#ifdef XPP_TIMER_DISPATCH_STACK_TOP
/* The target header names the software-timer dispatcher's callback stack top when it leaves
 * every callback at sp 4 mod 8. One verified word moves
 * the literal 4 bytes down, so every timer callback, stock's and ours, starts on an 8-byte
 * aligned sp (AAPCS). On the stock value the mods' NEON stores with a :64 alignment qualifier
 * fault on the camera and stop the timer thread. */
extern char software_timer_dispatch_stack_top[];
/* The dispatcher reads the literal from the first timer callback on, during startup. */
FM_HOOK_WORD((unsigned int)software_timer_dispatch_stack_top, XPP_TIMER_DISPATCH_STACK_TOP - 4u,
              XPP_TIMER_DISPATCH_STACK_TOP, FM_PHASE_STARTUP);
#endif
#endif

static int stop(void *context)
{
    x70_timer_stop(context);
    return 0;
}

int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms,
                    void (*callback)(void))
{
    int status;
#ifdef XPP_THUMB_MODS
    callback = XPP_STOCK_ENTRY(callback);
    if (!callback) return -22;
#endif
    if (x70_lifetime_stopping()) return X70_LIFETIME_STOPPING;
    if (timer->hold <= 0) {
        int hold = x70_lifetime_hold(stop, timer);
        if (hold < 0) return hold;
        timer->hold = hold;
    }
#ifdef A7_CARD_TARGET
    /* (ms, periodic, callback, &handle): the stock timer runs the callback on
     * thread `timer`; the period is milliseconds rounded up to 2.5 ms ticks. */
    status = software_timer_start((int)ms, (int)(id != X70_TIMER_ONESHOT), callback,
                                  (unsigned int *)&timer->handle);
#else
    status = ui_sys_start_timer((int)STOCK_TIMER_ID(id), (int)ms, callback, (int *)&timer->handle);
#endif
    timer->running = status == 0;
    return status;
}

int x70_timer_stop(struct x70_timer *timer)
{
    if (!timer->running) return 0;
    timer->running = 0;
#ifdef A7_CARD_TARGET
    return software_timer_cancel((unsigned int)timer->handle);
#else
    return ui_sys_stop_timer((int)timer->handle);
#endif
}

int x70_timer_cancel_stock(int handle)
{
#ifdef A7_CARD_TARGET
    return software_timer_cancel((unsigned int)handle);
#else
    return ui_sys_stop_timer(handle);
#endif
}
