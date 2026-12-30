#ifndef X70_TIMER_CLOCK_H
#define X70_TIMER_CLOCK_H
#include "timer_clock.h"

#define X70_TIMER_CLOCK_HZ 3000000u
/* The kernel tick word advances 10 per 10 ms timer interrupt (kernel_timer_tick,
 * kernel0 0x44e68), so one tick unit is 1 ms: 3000 timer counts at 3 MHz. */
#define X70_TIMER_CLOCK_COUNTS_PER_TICK 3000u
/* Raw unsigned tick for input callbacks that cannot enter the dispatcher.
 * Elapsed time is the unsigned difference of two readings, including at wrap. */
unsigned int FM_TimerClock_rawMilliseconds(void);
int FM_TimerClock_raw(struct timer_clock_raw *raw);
extern struct timer_clock_state x70_timer_clock_state;
/* Call once from setup before arming IRQ callbacks. Zero means valid;
 * negative means no timestamp may be used. Always retain out->raw on error.
 * Unsigned timestamp subtraction supports the ~24-minute counter wrap. */
int x70_timer_clock_read(struct timer_clock_sample *out);

/* One-shot timers and the coarse millisecond count work schedules them by.
 * The callback runs on the stock timer context; the caller owns the timer. */
typedef struct FM_TimerClockTimer {
    unsigned int handle;
    volatile unsigned int running;
} FM_TimerClockTimer;
typedef void (*FM_TimerClockCallback)(void);
/* Never waits, and may be called from tasks and interrupts. On EXR II it is
 * CPU0's clock: the build refuses it in code core 1 runs, so its times are
 * never compared between cores. Core 1 reads x70_timer_clock_read. */
unsigned int FM_TimerClock_milliseconds(void);
int FM_TimerClock_start(FM_TimerClockTimer *timer, unsigned int milliseconds,
                        FM_TimerClockCallback callback);
int FM_TimerClock_stop(FM_TimerClockTimer *timer);
int FM_TimerClock_cancel(unsigned int handle);

#endif
