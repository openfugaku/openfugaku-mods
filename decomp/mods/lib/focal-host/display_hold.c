#include "display_hold.h"
#include "fm_elapsed.h"

#define KIND 3u
#define STAMPED 4u
#define SHIFT 3
#define MASK (~0u >> SHIFT)

unsigned int FM_FocalDisplayHold_take(struct FM_FocalDisplayHoldWord *hold, enum FM_FocalDisplayHold next)
{
    for (;;) {
        const unsigned int old = hold->state;
        if (old & KIND) {
            if (__sync_bool_compare_and_swap(&hold->state, old, (old & ~KIND) | (unsigned int)next))
                return 0u;
        } else {
            unsigned int ticket = __sync_add_and_fetch(&hold->tickets, 1u) & MASK;
            if (!ticket) ticket = 1u;
            if (__sync_bool_compare_and_swap(&hold->state, old, ticket << SHIFT | (unsigned int)next))
                return ticket;
        }
    }
}

void FM_FocalDisplayHold_stamp(struct FM_FocalDisplayHoldWord *hold, unsigned int ticket, unsigned int now)
{
    for (;;) {
        const unsigned int old = hold->state;
        /* Freed, already stamped, or another take's: nothing to stamp. */
        if (!(old & KIND) || (old & STAMPED) || old >> SHIFT != ticket) return;
        if (__sync_bool_compare_and_swap(&hold->state, old, (now & MASK) << SHIFT | STAMPED | (old & KIND)))
            return;
    }
}

void FM_FocalDisplayHold_free(struct FM_FocalDisplayHoldWord *hold) { __sync_lock_release(&hold->state); }

int FM_FocalDisplayHold_stockFrame(struct FM_FocalDisplayHoldWord *hold)
{
    for (;;) {
        const unsigned int old = hold->state;
        if ((old & KIND) != FM_FOCAL_DISPLAY_HELD_TO_FRAME) return 0;
        if (__sync_bool_compare_and_swap(&hold->state, old, 0u)) return 1;
    }
}

enum FM_FocalDisplayHold FM_FocalDisplayHold_kind(const struct FM_FocalDisplayHoldWord *hold)
{
    return (enum FM_FocalDisplayHold)(hold->state & KIND);
}

unsigned int FM_FocalDisplayHold_waited(const struct FM_FocalDisplayHoldWord *hold, unsigned int now)
{
    const unsigned int state = hold->state;
    if (!(state & KIND) || !(state & STAMPED)) return 0u;
    return FM_Elapsed_sinceMasked(now, state >> SHIFT, MASK);
}
