#include "step_post.h"
#include "fm_elapsed.h"

#define STARTED 1u
#define QUEUED 2u
#define STAMPED 4u
#define FLAGS (STARTED | QUEUED | STAMPED)
#define STAMP_SHIFT 3
#define STAMP_MASK (~0u >> STAMP_SHIFT)

unsigned int FM_FocalStepPost_request(struct FM_FocalStepPost *post)
{
    unsigned int ticket = __sync_add_and_fetch(&post->tickets, 1u) & STAMP_MASK;
    if (!ticket) ticket = 1u;
    return __sync_bool_compare_and_swap(&post->state, 0u, ticket << STAMP_SHIFT | QUEUED) ? ticket : 0u;
}

void FM_FocalStepPost_posted(struct FM_FocalStepPost *post, unsigned int ticket, unsigned int now)
{
    /* Fails once the step started: it has no deadline left. */
    (void)__sync_bool_compare_and_swap(&post->state, ticket << STAMP_SHIFT | QUEUED,
                                       (now & STAMP_MASK) << STAMP_SHIFT | QUEUED | STAMPED);
}

void FM_FocalStepPost_unposted(struct FM_FocalStepPost *post) { __sync_lock_release(&post->state); }

int FM_FocalStepPost_overdue(const struct FM_FocalStepPost *post, unsigned int now,
                           unsigned int *waited_ms)
{
    const unsigned int state = post->state;
    *waited_ms = (state & FLAGS) == (QUEUED | STAMPED) ?
        FM_Elapsed_sinceMasked(now, state >> STAMP_SHIFT, STAMP_MASK) : 0u;
    return *waited_ms >= FM_FOCAL_STEP_RUN_MS;
}

void FM_FocalStepPost_start(struct FM_FocalStepPost *post) { (void)__sync_fetch_and_or(&post->state, STARTED); }

void FM_FocalStepPost_finish(struct FM_FocalStepPost *post) { __sync_lock_release(&post->state); }
