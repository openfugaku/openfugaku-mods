/* Pure rules of following the focus distance on X-Processor 4: no firmware state, so the host check runs them as
 * they are (lib/focus/tests/following_xp4.c). */
#include "following.h"

int FM_FocusXp4_opticsKnown(const struct FM_FocusXp4Optics *optics)
{
    return optics->distance_mm && optics->focal_tenths && optics->f_number_100;
}

int FM_FocusXp4_shownSame(const struct FM_FocusXp4Shown *a, const struct FM_FocusXp4Shown *b)
{
    if (!a->visible && !b->visible) return 1;   /* nothing on the screen either way */
    return a->visible == b->visible && a->revision == b->revision &&
           a->optics.distance_mm == b->optics.distance_mm && a->optics.focal_tenths == b->optics.focal_tenths &&
           a->optics.f_number_100 == b->optics.f_number_100;
}

void FM_FocusXp4_drawBegin(struct FM_FocusXp4Present *present)
{
    __atomic_store_n(&present->draws, present->draws + 1u, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);   /* seen before anything this draw reads or writes */
}

void FM_FocusXp4_drawEnd(struct FM_FocusXp4Present *present, const struct FM_FocusXp4Shown *shown)
{
    present->drawn = *shown;
    __atomic_store_n(&present->draws, present->draws + 1u, __ATOMIC_RELEASE);
}

int FM_FocusXp4_ask(struct FM_FocusXp4Present *present, const struct FM_FocusXp4Shown *now)
{
    unsigned int draws = __atomic_load_n(&present->draws, __ATOMIC_ACQUIRE);
    int on_screen = !(draws & 1u) && FM_FocusXp4_shownSame(now, &present->drawn);

    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (on_screen && __atomic_load_n(&present->draws, __ATOMIC_RELAXED) == draws) return 0;
    if (present->asked_in == draws && FM_FocusXp4_shownSame(now, &present->asked)) return 0;
    present->asked = *now;
    present->asked_in = draws;
    return 1;
}
