/* The deadline of work posted to another task's queue: how long the post
 * has waited for that task to start it. One word, so a reader never pairs
 * one post's state with another post's time.
 *
 * The poster arms the deadline before it posts (the task can start the work
 * at once, before the post call returns), and stamps it with a clock read
 * taken after the post. A stamp read before the post would count the time
 * the poster was preempted between its read and the post: the deadline
 * would come early (lib/focal-host/tests/interleave). Until it is
 * stamped the post has waited 0. A ticket ties the stamp to its own post,
 * so a poster that resumes late never stamps a later post with its older
 * read. */
#ifndef FM_POST_DEADLINE_H
#define FM_POST_DEADLINE_H

#include <stdint.h>
#include "fm_elapsed.h"

/* state: 0 when nothing waits; else bits 2..31 hold the ticket until the
 * post is stamped, then the stamp in ms (mod 2^30), with armed (1) and
 * stamped (2). */
struct FM_PostDeadline {
    volatile uint32_t state, tickets;
};

#define FM_POST_DEADLINE_ARMED 1u
#define FM_POST_DEADLINE_STAMPED 2u
#define FM_POST_DEADLINE_SHIFT 2
#define FM_POST_DEADLINE_MASK (~0u >> FM_POST_DEADLINE_SHIFT)

/* Before the post: the ticket to stamp it with. */
static inline uint32_t FM_PostDeadline_arm(struct FM_PostDeadline *deadline)
{
    uint32_t ticket = __sync_add_and_fetch(&deadline->tickets, 1u) & FM_POST_DEADLINE_MASK;
    if (!ticket) ticket = 1u;
    __sync_synchronize();
    deadline->state = ticket << FM_POST_DEADLINE_SHIFT | FM_POST_DEADLINE_ARMED;
    __sync_synchronize();
    return ticket;
}

/* After the queue took the post; `now` is read after the post. Stamps
 * nothing once the work started or another post armed. */
static inline void FM_PostDeadline_stamp(struct FM_PostDeadline *deadline, uint32_t ticket, uint32_t now)
{
    (void)__sync_bool_compare_and_swap(&deadline->state,
        ticket << FM_POST_DEADLINE_SHIFT | FM_POST_DEADLINE_ARMED,
        (now & FM_POST_DEADLINE_MASK) << FM_POST_DEADLINE_SHIFT | FM_POST_DEADLINE_ARMED |
            FM_POST_DEADLINE_STAMPED);
}

/* The work started, or the post was refused: nothing waits. */
static inline void FM_PostDeadline_clear(struct FM_PostDeadline *deadline)
{
    __sync_synchronize();
    deadline->state = 0u;
    __sync_synchronize();
}

/* A post is armed: it waits to start, stamped or not. */
static inline int FM_PostDeadline_waiting(const struct FM_PostDeadline *deadline)
{
    return (deadline->state & FM_POST_DEADLINE_ARMED) != 0u;
}

/* How long the post has waited at `now`: 0 when nothing waits, before the
 * stamp, and for a stamp newer than `now`. */
static inline uint32_t FM_PostDeadline_waited(const struct FM_PostDeadline *deadline, uint32_t now)
{
    const uint32_t state = deadline->state;
    if ((state & (FM_POST_DEADLINE_ARMED | FM_POST_DEADLINE_STAMPED)) !=
        (FM_POST_DEADLINE_ARMED | FM_POST_DEADLINE_STAMPED))
        return 0u;
    return FM_Elapsed_sinceMasked(now, state >> FM_POST_DEADLINE_SHIFT, FM_POST_DEADLINE_MASK);
}

/* Time left of a `wait` for the post to start: ~0u when nothing waits, the
 * whole wait before the stamp, 0 once it has passed. */
static inline uint32_t FM_PostDeadline_left(const struct FM_PostDeadline *deadline, uint32_t now,
                                            uint32_t wait)
{
    if (!FM_PostDeadline_waiting(deadline)) return ~0u;
    return FM_Elapsed_remainder(FM_PostDeadline_waited(deadline, now), wait);
}

#endif
