/* X-T4 2.12 provider of lib/frame-crew. Stock kernel functions and data are used by address (ARM state).
 *
 * Kernel (ThreadX SMP, the 2.12 build): a new thread starts on core 0 only; _tx_thread_core_exclude works on a running
 * thread, so each member moves itself to its own core first. The kernel switches floating-point state lazily and saves
 * only some registers, so this file and the work it runs must not touch a VFP or NEON register (the target builds this
 * code soft-float). */
#include "x70mod.h"
#include "fm_row_crew.h"
#include "../../../include/fm_frame_crew.h"

typedef uint32_t u32;
typedef uint8_t u8;

/* ---- stock kernel (the 2.12 kernel image; names from the ThreadX source) ---- */
typedef void (*entry_fn)(u32);
#define TX_THREAD_CREATE ((u32 (*)(void *, const char *, entry_fn, u32, void *, u32, u32, u32, u32, u32))0x000441ACu)
#define TX_THREAD_TERMINATE ((u32 (*)(void *))0x000459E0u)        /* a no-op on a thread that already finished */
#define TX_THREAD_DELETE ((u32 (*)(void *))0x00044360u)           /* 0 only for a finished or terminated thread (else 0x11) */
#define TX_CORE_EXCLUDE  ((u32 (*)(void *, u32))0x00048BD8u)      /* works on a running thread */
#define TX_SEM_CREATE    ((u32 (*)(void *, const char *, u32))0x00043C6Cu)   /* 0x20-byte object */
#define TX_SEM_GET       ((u32 (*)(void *, u32))0x00043E18u)
#define TX_SEM_CEIL_PUT  ((u32 (*)(void *, u32))0x00043ACCu)      /* a plain put with ceiling 0xFFFFFFFF */
#define TX_IDENTIFY      ((u8 *(*)(void))0x00048E14u)
#define TX_SLEEP         ((u32 (*)(u32))0x00044CC4u)
#define KTICK            (*(volatile u32 *)0x0005BB64u)          /* kernel tick, 10 ms (the ARM generic timer does not run here) */
#define TX_WAIT_FOREVER  0xFFFFFFFFu
#define TCB_PRIORITY     0x2C
#define TCB_NAME         0x28
#define TCB_STATE        0x30     /* 0 = ready, 1 = completed (the entry function returned), 2 = terminated */
#define TX_COMPLETED     1u
#define TCB_NEXT         0x8C
#define TCB_EXCL         0x98     /* low 4 bits: cores the thread is excluded from */
#define TX_CREATED       (*(u8 *volatile *)0x0005B538u)           /* thread list head, count */
#define TX_CREATED_N     (*(volatile u32 *)0x0005B544u)
#define TX_CURRENT       ((u8 *volatile *)0x0005B570u)            /* the thread running on each core */

#define CORES 4u
#define MEMBER_PRIO_MIN 6u                        /* never more urgent than 6, and never lower than the caller: helpers
                                                     at a lower priority starved the caller's own pipeline thread */
#define MEMBER_SLICE 1u                           /* kernel ticks: equal-priority threads on a core take turns */
#define READY_TIMEOUT 100u                        /* ticks to wait for a member to report from its core */
#define EXIT_SPINS 2000u                          /* looks at the threads before the first sleep */
#define EXIT_TICKS 50u                            /* ticks a member gets to return from its entry function at the frame's end */
#define DONE_TIMEOUT 3000u                        /* ticks (30 s) a member may take when the plan names no time */
#define YIELD_PRIO_MAX 14u

struct crew;
struct member {
    u8 tcb[0x100];                                /* the kernel uses 0xCC */
    u8 start[0x20];                               /* semaphore */
    struct crew *crew;
    u32 core, index, tick;
    u32 spare[4];
};

struct crew {
    struct member member[FM_FRAME_CREW_MEMBERS];
    u8 done[0x20], ready[0x20];                   /* semaphores */
    void (*work)(void *, u32);
    void *context;
    void (*leave)(void *, u32);
    void *leave_context;
    u32 made, sems_made, dead, wait_ticks;
    volatile u32 quit;
    const char *volatile gave_way_to;             /* the last thread a member slept for, for a debugger */
};
_Static_assert(sizeof(struct crew) <= sizeof(struct FM_FrameCrew), "the crew fits its storage");

static struct crew *of(struct FM_FrameCrew *crew) { return (struct crew *)(void *)crew; }

static inline void dmb(void) { __asm__ volatile("dmb ish" ::: "memory"); }
static inline u32 core_id(void) { u32 v; __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(v)); return v & 3u; }

/* ---- giving way: the camera pins each of its threads to one core, so a member at priority 6 on core 1 or 3 would hold
 * off every camera thread of priority 6 .. 14 pinned there for a whole frame (live view hitched while Clarity frames
 * drained). Once per kernel tick a member looks at the kernel's thread list; if a thread that may run on its core, at
 * its priority or lower, is ready but running on no core, it sleeps one tick, and then works a full tick before it
 * looks again, so it keeps about half its core. The list is read without the kernel lock: every pointer is range
 * checked and the walk is bounded, so a list changing under it only costs a wrong guess. ---- */
static inline u32 tcb_ok(const u8 *t) { return (u32)(uintptr_t)t >= 0x40000u && (u32)(uintptr_t)t < 0x08000000u && !((u32)(uintptr_t)t & 3u); }

static __attribute__((noinline)) const char *waiting_on(u32 core, u32 prio)
{
    const u8 *t = TX_CREATED;
    u32 n = TX_CREATED_N, k;
    if (n > 256)
        n = 256;
    for (k = 0; k < n && tcb_ok(t); k++) {
        u32 tp = *(volatile const u32 *)(t + TCB_PRIORITY);
        if (*(volatile const u32 *)(t + TCB_STATE) == 0 && tp >= prio && tp <= YIELD_PRIO_MAX
            && !(*(volatile const u32 *)(t + TCB_EXCL) & (1u << core))
            && t != TX_CURRENT[0] && t != TX_CURRENT[1] && t != TX_CURRENT[2] && t != TX_CURRENT[3]) {
            const char *nm = *(const char *volatile *)(t + TCB_NAME);
            return tcb_ok((const u8 *)nm) ? nm : "?";
        }
        t = *(const u8 *volatile *)(t + TCB_NEXT);
    }
    return 0;
}

uint32_t FM_FrameCrew_giveWay(struct FM_FrameCrew *crew, uint32_t index)
{
    struct member *m = &of(crew)->member[index];
    u32 t = KTICK;
    const char *who;
    if (t == m->tick)
        return 0;
    m->tick = t;
    who = waiting_on(m->core, *(volatile u32 *)(m->tcb + TCB_PRIORITY));
    if (!who)
        return 0;
    of(crew)->gave_way_to = who;
    TX_SLEEP(1);
    m->tick = KTICK;
    return 1;
}

void FM_FrameCrew_rest(void)
{
    TX_SLEEP(1);
}

/* ---- the threads ---- */

static void member_main(u32 argument)
{
    struct member *m = (struct member *)(uintptr_t)argument;
    struct crew *c = m->crew;
    TX_CORE_EXCLUDE(m->tcb, 0xFu & ~(1u << m->core));
    TX_SEM_CEIL_PUT(c->ready, 0xFFFFFFFFu);       /* on its core now: the creator blocks on this */
    for (;;) {                                    /* it works for this frame only: the end of the frame wakes it to return */
        TX_SEM_GET(m->start, TX_WAIT_FOREVER);
        dmb();
        if (c->quit)
            break;
        c->work(c->context, m->index);
        dmb();
        TX_SEM_CEIL_PUT(c->done, 0xFFFFFFFFu);
    }
    if (c->leave)
        c->leave(c->leave_context, m->index);
    TX_SEM_CEIL_PUT(c->ready, 0xFFFFFFFFu);       /* nothing is left to do but return: FM_FrameCrew_end blocks on this */
}

static void drain(void *sem)
{
    u32 n;
    for (n = 0; n < 16 && TX_SEM_GET(sem, 0) == 0; n++)
        ;
}

uint32_t FM_FrameCrew_begin(struct FM_FrameCrew *crew, const struct FM_FrameCrewPlan *plan)
{
    struct crew *c = of(crew);
    u32 me, prio, i, k, n, bad = 0, members = plan->members;
    c->quit = 0;
    c->made = 0;
    c->leave = plan->leave;
    c->leave_context = plan->context;
    c->wait_ticks = plan->wait_ticks ? plan->wait_ticks : DONE_TIMEOUT;
    if (c->dead)
        return 0;
    if (members > FM_FRAME_CREW_MEMBERS)
        members = FM_FRAME_CREW_MEMBERS;
    if (!c->sems_made) {                          /* the semaphores are made once; threads are made per frame */
        c->sems_made = 1;
        if (TX_SEM_CREATE(c->done, plan->names[0], 0) != 0 || TX_SEM_CREATE(c->ready, plan->names[0], 0) != 0) {
            c->dead = 1;
            return 0;
        }
        for (k = 0; k < FM_FRAME_CREW_MEMBERS; k++)
            if (TX_SEM_CREATE(c->member[k].start, plan->names[0], 0) != 0) {
                c->dead = 1;
                return 0;
            }
    }
    drain(c->done);
    drain(c->ready);
    for (k = 0; k < FM_FRAME_CREW_MEMBERS; k++)
        drain(c->member[k].start);
    me = core_id();
    prio = *(volatile u32 *)(TX_IDENTIFY() + TCB_PRIORITY);
    if (prio > 31 || prio < MEMBER_PRIO_MIN)
        prio = MEMBER_PRIO_MIN;
    for (i = 0, k = 0; i < CORES && k < members; i++) {
        struct member *m = &c->member[k];
        u32 core = plan->own_core ? (me + i) % CORES : i;     /* the caller's core first, or not at all */
        if (!plan->own_core && core == me)
            continue;
        m->crew = c;
        m->core = core;
        m->index = k;
        if (TX_THREAD_CREATE(m->tcb, plan->names[k], member_main, (u32)(uintptr_t)m, (u8 *)plan->stacks + k * plan->stack_bytes,
                             plan->stack_bytes, prio, prio, MEMBER_SLICE, 1) != 0)
            break;
        k++;
    }
    c->made = k;
    for (n = 0; n < k; n++)                       /* every created member must report, or none is used this frame */
        if (TX_SEM_GET(c->ready, READY_TIMEOUT) != 0)
            bad = 1;
    return bad ? 0 : k;
}

void FM_FrameCrew_wake(struct FM_FrameCrew *crew, uint32_t count, void (*work)(void *, uint32_t), void *context)
{
    struct crew *c = of(crew);
    u32 i;
    c->work = work;
    c->context = context;
    for (i = 0; i < count && i < c->made; i++)
        c->member[i].tick = KTICK;
    dmb();
    for (i = 0; i < count && i < c->made; i++)
        TX_SEM_CEIL_PUT(c->member[i].start, 0xFFFFFFFFu);
}

void FM_FrameCrew_limit(struct FM_FrameCrew *crew, uint32_t wait_ticks)
{
    of(crew)->wait_ticks = wait_ticks;
}

int FM_FrameCrew_wait(struct FM_FrameCrew *crew, uint32_t count)
{
    struct crew *c = of(crew);
    u32 i, done = 1;
    for (i = 0; i < count && i < c->made; i++)
        if (TX_SEM_GET(c->done, c->wait_ticks) != 0) {
            c->dead = 1;                          /* a member that never finishes: no member is used again */
            done = 0;
            break;                                /* the others may be waiting for it: the caller stops them now */
        }
    dmb();
    return (int)done;
}

/* Whether a core still runs this thread. The kernel clears the word when it has put the thread's registers away, its last
 * write to the thread's stack; it does not wait for that when it ends a thread that another core runs. */
static u32 on_a_core(const u8 *tcb)
{
    return tcb == TX_CURRENT[0] || tcb == TX_CURRENT[1] || tcb == TX_CURRENT[2] || tcb == TX_CURRENT[3];
}

/* Every thread made for the frame is gone when this returns 1: each one is woken to return from its entry function,
 * given EXIT_TICKS to finish, terminated (a no-op for a finished thread), seen to have left its core and deleted. From
 * then on it runs no instruction, however late it would have woken up. A thread that stays on its core, or that the
 * kernel does not delete, is left, and the caller then keeps the block. */
uint32_t FM_FrameCrew_end(struct FM_FrameCrew *crew)
{
    struct crew *c = of(crew);
    u32 k, t, gone = 1, left = 0;
    c->quit = 1;
    dmb();
    for (k = 0; k < c->made; k++)
        TX_SEM_CEIL_PUT(c->member[k].start, 0xFFFFFFFFu);
    /* The caller blocks, for the member that shares its core and priority to run at once. */
    for (k = 0; k < c->made; k++)
        if (TX_SEM_GET(c->ready, EXIT_TICKS) != 0)
            break;
    for (t = 0; t < EXIT_SPINS + EXIT_TICKS; t++) {   /* all but over: look in a short spin first */
        left = 0;
        for (k = 0; k < c->made; k++)
            if (*(volatile u32 *)(c->member[k].tcb + TCB_STATE) != TX_COMPLETED)
                left++;
        if (!left)
            break;
        if (t >= EXIT_SPINS)
            TX_SLEEP(1);
    }
    for (k = 0; k < c->made; k++)
        TX_THREAD_TERMINATE(c->member[k].tcb);
    if (left)                                     /* a core about to start an ended thread still does, for a moment */
        TX_SLEEP(1);
    for (k = 0; k < c->made; k++) {
        for (t = 0; t < EXIT_SPINS + EXIT_TICKS && on_a_core(c->member[k].tcb); t++)
            if (t >= EXIT_SPINS)
                TX_SLEEP(1);
        if (on_a_core(c->member[k].tcb) || TX_THREAD_DELETE(c->member[k].tcb) != 0)
            gone = 0;
    }
    if (!gone)
        c->dead = 1;
    c->made = 0;
    return gone;
}
