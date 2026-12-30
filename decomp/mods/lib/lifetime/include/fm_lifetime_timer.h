#ifndef FM_LIFETIME_TIMER_H
#define FM_LIFETIME_TIMER_H

/* Stock software timers (ui_sys_start_timer). id X70_TIMER_ONESHOT fires
 * once; any other id repeats every ms. Restarting a timer reuses its entry. */
#define X70_TIMER_PERIODIC 0
#define X70_TIMER_ONESHOT 0x10f
struct x70_timer {
    unsigned int handle;
    int hold;
    volatile unsigned int running;
};
int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms,
                    void (*callback)(void));
int x70_timer_stop(struct x70_timer *timer);
#if defined(__aarch64__)
/* x70_timer_start with the callback on the stock `timer` task itself (core 3),
 * which runs while core 0 is stuck. The callback must not block, take long or
 * call the UI: every other timer callback waits behind it. x70_timer_stop
 * stops it. */
int FM_LifetimeTimer_startOnTimerTask(struct x70_timer *timer, unsigned int id, unsigned int ms,
                                      void (*callback)(void));
/* 1 once stock can no longer call into the region for any timer stopped so
 * far; otherwise 0, and the caller asks again later. x70_timer_stop alone
 * does not guarantee it: the `timer` task may already hold the callback. Ask
 * before the region's code goes away; TEARDOWN does. Never wait for it on the
 * `timer` task. */
int FM_LifetimeTimer_quiescent(void);
/* Timer starts refused with -16 because the image's timer pool was full. */
extern volatile unsigned int FM_LifetimeTimer_refusals;
#endif

#endif
