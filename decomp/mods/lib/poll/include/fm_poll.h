/* Bounded polls: see ../../event/README.md, "No polling".
 * Use a bounded state machine only when stock offers no event.
 *
 *     static int capture_drained(void) { ... }
 *     static void drained(enum FM_PollResult result) { ... }
 *     FM_POLL_DEFINE(drain, FM_PHASE_MAIN);
 *     FM_Poll_start(&drain, capture_drained, 100, 5000, drained);
 */
#ifndef FM_POLL_H
#define FM_POLL_H

#include "fm_critical_sections.h"
#include "fm_work.h"
#include "fm_lifetime_drain.h"

enum FM_PollResult {
    FM_POLL_DONE = 1,       /* the predicate returned nonzero */
    FM_POLL_TIMED_OUT,      /* the deadline passed first */
    FM_POLL_CANCELED,       /* FM_Poll_cancel or teardown */
};

typedef struct FM_Poll {
    const FM_Work *work;
    struct x70_lifetime_drain drain;
    int (*predicate)(void);
    void (*done)(enum FM_PollResult);
    unsigned int period_ms, deadline, next_check;
    unsigned int state;
    FM_CriticalLock lock;
} FM_Poll;

void FM_Poll_run(FM_Poll *poll);
void FM_Poll_init(FM_Poll *poll, const FM_Work *work);
/* phase: the phase the predicate and done need (FM_WORK_DEFINE). */
#define FM_POLL_DEFINE(name, phase) \
    static X70_SHARED FM_Poll name; \
    static void FM_CAT(fm_poll_run_, name)(void) { FM_Poll_run(&(name)); } \
    FM_WORK_DEFINE(FM_CAT(fm_poll_work_, name), FM_CAT(fm_poll_run_, name), phase); \
    static void FM_CAT(fm_poll_init_, name)(void) { \
        FM_Poll_init(&(name), &FM_CAT(fm_poll_work_, name)); \
    } \
    FM_ON(FM_BootScreenOn, FM_CAT(fm_poll_init_, name))

/* Check on the stock timer task until the predicate holds or the deadline
 * passes, then call done once. The first check runs after one period;
 * period >= 10 ms and deadline <= 60000 ms. Restart is refused (-16).
 * Returns 0 on success or a negative status on refusal. If scheduling fails
 * after the poll starts, done reports FM_POLL_CANCELED. Task context. */
int FM_Poll_start(FM_Poll *poll, int (*predicate)(void), unsigned int period_ms,
                  unsigned int deadline_ms, void (*done)(enum FM_PollResult));
/* Stop a running poll and report FM_POLL_CANCELED once. */
void FM_Poll_cancel(FM_Poll *poll);
#endif
