/* The frame step's post before 96a60f2283a (kit 152): its state in three
 * words, the overdue check after a refused request, and the wait measured as
 * a raw `now - posted_ms`. A task that read the clock before another task
 * posted the step measured -1 ms as 4294967295 ms and latched STEP_NOT_RUN. */
#include "historic.h"

#define FM_FOCAL_STEP_RUN_MS 3000u
static volatile unsigned int queued, started, posted_ms;

static void reset(void) { queued = started = posted_ms = 0u; }

static int overdue(unsigned int now, unsigned int *waited_ms)
{
    *waited_ms = now - posted_ms;
    return queued && !started && *waited_ms >= FM_FOCAL_STEP_RUN_MS;
}

static unsigned int request(unsigned int now, unsigned int *lost_ms)
{
    *lost_ms = 0u;
    if (!__sync_bool_compare_and_swap(&queued, 0u, 1u)) return 0;
    started = 0u;
    posted_ms = now;
    return 1;
}

static void unposted(void) { __sync_lock_release(&queued); }
static int start(void) { started = 1u; return 1; }
static void finish(void) { __sync_lock_release(&queued); }

const struct Historic_StepPost historic_step_post_separate_words = {
    "before 96a60f2283a (raw now - posted_ms)", reset, overdue, request, 0, unposted, start, finish, 1,
};
