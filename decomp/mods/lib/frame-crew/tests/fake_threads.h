#ifndef FAKE_THREADS_H
#define FAKE_THREADS_H
/* lib/frame-crew's provider for host tests: real threads, so that the rows are truly taken side by side. One of them can be
 * lost: it stops at a point the test calls (fake_point), and wait gives up on it. What end then finds is the test's
 * choice: a thread that wakes up late and goes on until it returns, one that is ended where it stands, or one that stays. */
#include "fm_frame_crew.h"
#include <assert.h>
#include <pthread.h>
#include <string.h>
#include <unistd.h>

struct fake_crew {
    pthread_t thread[FM_FRAME_CREW_MEMBERS];
    struct { struct fake_crew *crew; uint32_t member; } start[FM_FRAME_CREW_MEMBERS];
    void (*work)(void *, uint32_t);
    void *context;
    uint32_t made, unjoined;
};
_Static_assert(sizeof(struct fake_crew) <= sizeof(struct FM_FrameCrew), "fits");

static struct {
    uint32_t members_refused;       /* the last ones are not made */
    uint32_t never_done;            /* wait answers 0 once this many waits have passed (0: never) */
    uint32_t cannot_end;
    uint32_t limit;                 /* the last one set */
    uint32_t alive, begun, ended, waits, given_way, rests;
    enum { FAKE_WAKES_LATE, FAKE_IS_ENDED, FAKE_STAYS } lost_thread;
    uint32_t points_left;           /* the thread that calls the last of them is lost there (0: none) */
    uint32_t held, go_on;           /* 1 + the lost member; it may move again */
} fake;
static _Thread_local uint32_t fake_member;      /* 1 + its number */

static inline void fake_point(void)
{
    if (!fake_member || !__atomic_load_n(&fake.points_left, __ATOMIC_ACQUIRE) ||
        __atomic_fetch_sub(&fake.points_left, 1, __ATOMIC_ACQ_REL) != 1)
        return;
    __atomic_store_n(&fake.held, fake_member, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&fake.go_on, __ATOMIC_ACQUIRE))
        usleep(20);
    if (fake.lost_thread == FAKE_IS_ENDED)
        pthread_exit(0);
}

static inline uint32_t fake_begin(struct FM_FrameCrew *crew, const struct FM_FrameCrewPlan *plan)
{
    struct fake_crew *f = (struct fake_crew *)(void *)crew;
    uint32_t k;
    assert(plan->stacks && !((uintptr_t)plan->stacks & 7u) && plan->stack_bytes >= 4096u && !fake.alive);
    for (k = 0; k < plan->members; ++k) {
        assert(plan->names[k]);
        memset((char *)plan->stacks + k * plan->stack_bytes, 0xEF, plan->stack_bytes);  /* the stacks are the threads' */
    }
    f->made = fake.alive = plan->members - (fake.members_refused < plan->members ? fake.members_refused : plan->members);
    ++fake.begun;
    return f->made;
}
uint32_t FM_FrameCrew_begin(struct FM_FrameCrew *crew, const struct FM_FrameCrewPlan *plan) { return fake_begin(crew, plan); }

static uint32_t fake_busy;                      /* members that have not done their work */

static void *fake_main(void *argument)
{
    struct { struct fake_crew *crew; uint32_t member; } *s = argument;
    fake_member = s->member + 1;
    s->crew->work(s->crew->context, s->member);
    fake_point();
    __atomic_fetch_sub(&fake_busy, 1, __ATOMIC_ACQ_REL);
    return 0;
}

void FM_FrameCrew_wake(struct FM_FrameCrew *crew, uint32_t count, void (*work)(void *, uint32_t), void *context)
{
    struct fake_crew *f = (struct fake_crew *)(void *)crew;
    uint32_t k;
    assert(count <= f->made && fake.alive);
    f->work = work;
    f->context = context;
    fake_busy = count;
    for (k = 0; k < count; ++k) {
        f->start[k].crew = f;
        f->start[k].member = k;
        assert(!pthread_create(&f->thread[k], 0, fake_main, &f->start[k]));
    }
}

void FM_FrameCrew_limit(struct FM_FrameCrew *crew, uint32_t wait_ticks) { (void)crew; assert(wait_ticks); fake.limit = wait_ticks; }

int FM_FrameCrew_wait(struct FM_FrameCrew *crew, uint32_t count)
{
    struct fake_crew *f = (struct fake_crew *)(void *)crew;
    uint32_t k;
    ++fake.waits;
    while (__atomic_load_n(&fake_busy, __ATOMIC_ACQUIRE))
        if (__atomic_load_n(&fake.held, __ATOMIC_ACQUIRE)) {
            usleep(300);            /* the wait runs out while the others work, or wait for the lost one */
            f->unjoined = count;
            return 0;
        }
    for (k = 0; k < count; ++k)
        assert(!pthread_join(f->thread[k], 0));
    return !fake.never_done || fake.waits < fake.never_done;
}

uint32_t FM_FrameCrew_giveWay(struct FM_FrameCrew *crew, uint32_t member)
{
    (void)crew;
    fake_point();
    __atomic_fetch_add(&fake.given_way, 1, __ATOMIC_RELAXED);
    return member == 1;
}

void FM_FrameCrew_rest(void)
{
    __atomic_fetch_add(&fake.rests, 1, __ATOMIC_RELAXED);
    usleep(20);
}

uint32_t FM_FrameCrew_end(struct FM_FrameCrew *crew)
{
    struct fake_crew *f = (struct fake_crew *)(void *)crew;
    uint32_t k;
    if (f->unjoined && fake.lost_thread == FAKE_STAYS) {
        for (k = 0; k < f->unjoined; ++k)
            if (k + 1 != fake.held)
                assert(!pthread_join(f->thread[k], 0));
        f->unjoined = 0;            /* fake_let_go joins the last one */
        f->made = 0;
        return 0;
    }
    __atomic_store_n(&fake.go_on, 1, __ATOMIC_RELEASE);
    for (k = 0; k < f->unjoined; ++k)
        assert(!pthread_join(f->thread[k], 0));
    f->unjoined = 0;
    if (fake.cannot_end)
        return 0;
    fake.alive = f->made = 0;
    ++fake.ended;
    return 1;
}

/* A thread that stayed (FAKE_STAYS) wakes up long after everything is over. */
static inline void fake_let_go(struct FM_FrameCrew *crew)
{
    __atomic_store_n(&fake.go_on, 1, __ATOMIC_RELEASE);
    assert(!pthread_join(((struct fake_crew *)(void *)crew)->thread[fake.held - 1], 0));
}
#endif
