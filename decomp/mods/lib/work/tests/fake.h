#ifndef FM_WORK_TEST_FAKE_H
#define FM_WORK_TEST_FAKE_H

#include "x70_timer_clock.h"

/* The host substitutes for timer-clock record the clock and the armed
 * callback; the test advances and fires them by hand. */
extern unsigned int fake_now;
extern unsigned int fake_timer_starts, fake_timer_stops, fake_last_ms;
extern int fake_start_error, fake_stop_error;
extern unsigned int fake_armed;
/* Timers started and not yet stopped. As with ThreadX, a one-shot timer that
 * fired stays created, linked into stock's timer list, until it is stopped. */
extern unsigned int fake_created;

void fake_advance(unsigned int ms);
void fake_fire(void);
FM_TimerClockCallback fake_callback(void);

#endif
