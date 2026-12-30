/* The frame step's post before the interleaving checks (origin/main at
 * 8db75f9f400): the post stamped with the requester's clock read, taken
 * before the post. A requester preempted between its read and the post
 * started the deadline early, so a step that had waited under 3 s could be
 * counted overdue (step_post_interleave_check.c, seed 2). */
#include "historic.h"

#define FM_FOCAL_STEP_RUN_MS 3000u
#define STARTED 1u
#define QUEUED 2u
#define STAMP_SHIFT 2
#define STAMP_MASK (~0u >> STAMP_SHIFT)
static volatile unsigned int state;

static void reset(void) { state = 0u; }

static unsigned int request(unsigned int now, unsigned int *lost_ms)
{
    *lost_ms = 0u;
    return __sync_bool_compare_and_swap(&state, 0u, now << STAMP_SHIFT | QUEUED);
}

static int overdue(unsigned int now, unsigned int *waited_ms)
{
    const unsigned int current = state;
    const unsigned int waited = (now - (current >> STAMP_SHIFT)) & STAMP_MASK;
    *waited_ms = waited > STAMP_MASK / 2 ? 0u : waited;
    return (current & (QUEUED | STARTED)) == QUEUED && *waited_ms >= FM_FOCAL_STEP_RUN_MS;
}

static void unposted(void) { __sync_lock_release(&state); }
static int start(void) { (void)__sync_fetch_and_or(&state, STARTED); return 1; }
static void finish(void) { __sync_lock_release(&state); }

const struct Historic_StepPost historic_step_post_stamped_at_request = {
    "before the interleaving checks (stamped at the request)", reset, overdue, request, 0, unposted,
    start, finish, 0,
};
