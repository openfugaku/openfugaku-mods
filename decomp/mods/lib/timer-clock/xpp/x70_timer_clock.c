#include "../include/x70_timer_clock.h"
#include "x70mod.h"
#include "xpp_stock_entry.h"

extern int dispatch_get_milliseconds(int *milliseconds);
extern int software_timer_start(int milliseconds, int periodic,
                                void (*callback)(void), unsigned int *handle);
extern int software_timer_cancel(unsigned int handle);

X70_SHARED struct timer_clock_state x70_timer_clock_state;

/* X-Processor Pro and 4 have only the stock dispatch millisecond clock. Its
 * resolution is one millisecond, so the raw tick is the millisecond count and
 * the nominal timestamp scales it to the 3 MHz rate. */
int x70_timer_clock_read(struct timer_clock_sample *out)
{
    int milliseconds = 0;
    (void)dispatch_get_milliseconds(&milliseconds);
    if (milliseconds < 0) return -1;
    out->raw.tick = (unsigned int)milliseconds;
    out->raw.count = 0;
    out->raw.reload = 1000u;
    out->raw.control = 0;
    out->timestamp = (unsigned int)milliseconds * (X70_TIMER_CLOCK_HZ / 1000u);
    out->direction = 1;
    return 0;
}

unsigned int FM_TimerClock_milliseconds(void)
{
    int milliseconds = 0;
    (void)dispatch_get_milliseconds(&milliseconds);
    /* The dispatch ABI uses int for a wrapping 32-bit counter. Clamping
     * the high half to zero would freeze elapsed-time checks for 25 days. */
    return (unsigned int)milliseconds;
}

/* The X-Processor Pro and 4 stock timer takes an explicit periodic flag;
 * zero is one-shot. */
int FM_TimerClock_start(FM_TimerClockTimer *timer, unsigned int milliseconds,
                        FM_TimerClockCallback callback)
{
    int status;
    if (!timer || !callback || milliseconds > 0x7fffffffu) return -22;
#ifdef XPP_THUMB_MODS
    /* The stock dispatcher enters the callback in ARM state: hand it the
     * callback's ARM veneer, as lib/lifetime's timer does, and refuse when
     * the build emitted none. */
    callback = XPP_STOCK_ENTRY(callback);
    if (!callback) return -22;
#endif
    status = software_timer_start((int)milliseconds, 0, callback, &timer->handle);
    timer->running = status == 0;
    return status;
}

int FM_TimerClock_stop(FM_TimerClockTimer *timer)
{
    if (!timer || !timer->running) return 0;
    timer->running = 0;
    return software_timer_cancel(timer->handle);
}

int FM_TimerClock_cancel(unsigned int handle)
{
    return software_timer_cancel(handle);
}
