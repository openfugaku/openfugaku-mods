/* The frame step's post before 649207beb65 (kit 151), as runtime.c had it:
 * a step queued longer than 500 ms counted lost and was posted again, and
 * every posted copy worked. A slow layout only delays a step, so the delayed
 * copy and the new one both ran, and each loss added a copy for good. */
#include "historic.h"

#define STEP_LOST_MS 500u
static volatile unsigned int queued, queued_ms, step_running;

static void reset(void) { queued = queued_ms = step_running = 0u; }

static unsigned int request(unsigned int now, unsigned int *lost_ms)
{
    *lost_ms = 0u;
    if (queued && !step_running && now - queued_ms >= STEP_LOST_MS &&
        __sync_bool_compare_and_swap(&queued, 1u, 0u))
        *lost_ms = now - queued_ms;
    if (!__sync_bool_compare_and_swap(&queued, 0u, 1u)) return 0;
    queued_ms = now;
    return 1;
}

static void unposted(void) { __sync_lock_release(&queued); }
static int start(void) { step_running = 1u; return 1; }
static void finish(void) { step_running = 0u; __sync_lock_release(&queued); }

const struct Historic_StepPost historic_step_post_reposting = {
    "before 649207beb65 (posted again after 500 ms)", reset, 0, request, 0, unposted, start, finish, 0,
};
