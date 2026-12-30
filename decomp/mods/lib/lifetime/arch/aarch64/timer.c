/* Stock software timers that TEARDOWN stops (x70_lifetime.h), on the AArch64
 * bodies. Expiry comes from stock's software_timer_start/timer_delete_impl:
 * the callback stock calls runs on the `timer` task, which the hardware tick
 * timer wakes on core 3 (not the ThreadX tick of core 0), with the handle as
 * its argument. Stock
 * rounds a period up to 2.5 ms ticks.
 *
 * x70_timer_start runs the callback on a thread of this library, never on the
 * UI system thread (uiSYST) that runs ui_sys_start_timer callbacks: every XP5
 * body gives that thread a 1 KiB stack right above its own TCB (tx_thread_create
 * in uisys_thread_create: X-S20 3.30, X-T5 4.31 and X-H2S 7.30 0x55ff0, X-H2
 * 5.30 the same, X-E5 1.12 and X-M5 1.30 0x96ff8), and a settings write from a
 * callback runs through it into the TCB (overflows on the X-E5, a crash in the
 * X-S20 emulator). The expiry queues the callback for the thread, created
 * on the first x70_timer_start in the caller's context with a 16 KiB stack, and
 * TEARDOWN removes it while it waits. A slot's generation changes whenever its
 * timer stops, so an expiry still queued for a stopped or restarted timer does
 * nothing.
 *
 * FM_LifetimeTimer_startOnTimerTask runs the callback on the `timer` task
 * itself, so it still runs when core 0 is stuck. Every other timer callback
 * waits behind it: it must not block, take long or call the UI.
 *
 * Deleting a timer does not stop a call stock already loaded on core 3, so
 * region code may still be entered after x70_timer_stop returns.
 * FM_LifetimeTimer_quiescent closes that window: the `timer` task calls
 * callbacks one at a time, so once it has run a one-shot started after the
 * deletes, no earlier call is pending or running.
 *
 * The slots live in a fixed pool here: struct x70_timer keeps the pool
 * index + 1 in `handle`; the slot keeps the stock handle. */
#include "x70mod.h"
#include "api.h"   /* the body's tx_thread_*, tx_queue_* (ledger signatures) */
#include "x70_lifetime.h"

typedef uint32_t u32;
typedef uintptr_t uptr;

#define TX_THREAD_BYTES 0x158u       /* sizeof(TX_THREAD) */
#define TX_QUEUE_BYTES 0x68u         /* sizeof(TX_QUEUE), checked by tx_queue_create_checked */
#define TX_WAIT_FOREVER 0xffffffffu
#define RUNNER_STACK_BYTES 0x4000u
/* A smaller number than the idle threads, or the thread never runs: idle0..idle3 are created at
 * priority 15 on XP5 (rtos_task_create in the bring-up function: X-S20 3.30 0x14d95f0, X-T5 4.31
 * 0x14d9fa0, X-H2 5.30 0x14e20ac, X-H2S 7.30 0x1801c54, X-E5 1.12 and X-M5 1.30 0x881194), and
 * the other stock threads run at 0..13 (X-E5 camera thread list at 0xa0378). */
#define RUNNER_PRIORITY 13u
/* One slot per struct x70_timer that is running; a one-shot that fired keeps its slot until its
 * owner restarts or stops it (the owner's struct names the slot, so only the owner can let go).
 * The pool therefore covers every timer the mods of one image own at once. */
#ifndef X70_TIMER_SLOTS
#define X70_TIMER_SLOTS 32u
#endif
#define RUNNER_SLOTS (2u * X70_TIMER_SLOTS) /* queued expiries: one per timer slot, twice over */
#define EINVAL_REFUSED (-22)
#define BUSY_REFUSED (-16)

/* software_timer_start and timer_delete_impl are declared by the body's api.h. periodic repeats only at 1. */

struct slot {
    unsigned int handle;              /* stock's; written before the timer can expire */
    u32 direct;                       /* run on the `timer` task */
    void (*volatile callback)(void);
    volatile u32 generation;          /* 24 bits travel with each posted expiry */
    u32 claimed;
};

static struct slot slots[X70_TIMER_SLOTS];
static u32 deletes;                   /* stock timers deleted so far */
static u32 covered, drained;          /* deletes before the barrier in flight, and the last one run */
static u32 barrier_pending;
/* Starts refused because every slot was taken; a guide or a trial reads it by name. */
volatile unsigned int FM_LifetimeTimer_refusals;

static void run(u32 argument)
{
    u32 index = argument & 0xffu;
    void (*callback)(void);
    if (index >= X70_TIMER_SLOTS || slots[index].generation != argument >> 8) return;
    callback = slots[index].callback;
    if (callback) callback();
}

/* A target using stock-task for storage also needs a registered timer
 * task. Stock malloc/free require an id, including from callbacks. */
extern int x70_stock_task_start(void (*entry)(unsigned long long), unsigned long long argument,
                                void *stack, unsigned int bytes, unsigned int priority)
    __attribute__((weak));
extern void x70_stock_task_stop(int id) __attribute__((weak));

struct runner {
    unsigned long long thread[TX_THREAD_BYTES / 8];
    unsigned long long queue[TX_QUEUE_BYTES / 8];
    u32 area[RUNNER_SLOTS];
    volatile u32 waiting;            /* parked in tx_queue_receive */
    int hold;
    int stock_id;
    unsigned long long stack[RUNNER_STACK_BYTES / 8];
};

X70_SHARED static struct runner *volatile runner;
X70_SHARED static volatile int starting;

static void deliver(u32 index)
{
    struct runner *r = runner;
    u32 argument = index | (slots[index].generation & 0xffffffu) << 8;
    if (r) (void)tx_queue_send(r->queue, &argument, 0);
}

/* Stock's callback, on the `timer` task. */
static void expire(unsigned int handle)
{
    u32 i;
    for (i = 0; i < X70_TIMER_SLOTS; ++i) {
        void (*callback)(void);
        if (!__atomic_load_n(&slots[i].claimed, __ATOMIC_ACQUIRE) || slots[i].handle != handle)
            continue;
        callback = slots[i].callback;
        if (!slots[i].direct) deliver(i);
        else if (callback) callback();
        break;
    }
}

/* Stock's callback of the barrier one-shot, on the `timer` task. */
static void barrier(unsigned int handle)
{
    (void)handle;
    __atomic_store_n(&drained, covered, __ATOMIC_RELEASE);
    __atomic_store_n(&barrier_pending, 0u, __ATOMIC_RELEASE);
}

int FM_LifetimeTimer_quiescent(void)
{
    u32 wanted = __atomic_load_n(&deletes, __ATOMIC_ACQUIRE), idle = 0;
    unsigned int handle;
    if (__atomic_load_n(&drained, __ATOMIC_ACQUIRE) == wanted) return 1;
    if (__atomic_compare_exchange_n(&barrier_pending, &idle, 1u, 0,
                                    __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
        covered = wanted;
        if (software_timer_start(1u, 0, barrier, &handle))   /* no free stock timer: ask again */
            __atomic_store_n(&barrier_pending, 0u, __ATOMIC_RELEASE);
    }
    return 0;
}

static void runner_main(u32 input)
{
    struct runner *r = (struct runner *)(uptr)input;
    for (;;) {
        u32 argument = 0;
        r->waiting = 1;
        __sync_synchronize();
        if (tx_queue_receive(r->queue, &argument, TX_WAIT_FOREVER) != 0) {
            r->waiting = 0;
            continue;
        }
        r->waiting = 0;
        __sync_synchronize();
        run(argument);
    }
}

static void stock_entry(unsigned long long input)
{
    runner_main((u32)input);
}

/* TEARDOWN: only while the thread waits for work and the `timer` task has passed
 * the barrier: an expiry it had already loaded may still be sending to the
 * queue. An expiry left in the queue is stale (its slot's generation moved on)
 * and is dropped with it, so the queue's order does not matter. */
static int stop_runner(void *context)
{
    struct runner *r = context;
    if (!r->waiting || !FM_LifetimeTimer_quiescent()) return X70_LIFETIME_BUSY;
    if (r->stock_id) {
        x70_stock_task_stop(r->stock_id);
    } else {
        (void)tx_thread_terminate(r->thread);
        (void)tx_thread_delete(r->thread);
    }
    (void)tx_queue_delete(r->queue);
    runner = 0;
    x70_free(r);
    return 0;
}

static int start_runner(void)
{
    struct runner *r = runner;
    if (r) return 0;
    if (__sync_lock_test_and_set(&starting, 1)) return BUSY_REFUSED;
    r = runner;
    if (r) goto out;
    /* ThreadX words are 32 bits here: the thread input carries the pointer. */
    r = x70_calloc(1, sizeof *r);
    if (!r || (uptr)r > 0xffffffffu) goto fail;
    if (tx_queue_create_checked(r->queue, "fujimod timer", 1, r->area, sizeof r->area,
                                TX_QUEUE_BYTES) != 0)
        goto fail;
    r->hold = x70_lifetime_hold(stop_runner, r);
    if (r->hold <= 0) {
        (void)tx_queue_delete(r->queue);
        goto fail;
    }
    if (x70_stock_task_start) {
        if (!x70_stock_task_stop) goto release_hold;
        r->stock_id = x70_stock_task_start(stock_entry, (uptr)r, r->stack, RUNNER_STACK_BYTES, RUNNER_PRIORITY);
        if (r->stock_id <= 0) goto release_hold;
    } else if (tx_thread_create(r->thread, "fujimod timer", runner_main, (u32)(uptr)r, r->stack,
                                RUNNER_STACK_BYTES, RUNNER_PRIORITY, RUNNER_PRIORITY, 0, 1) != 0) {
        goto release_hold;
    }
    runner = r;
    goto out;
release_hold:
    x70_lifetime_release(r->hold);
    (void)tx_queue_delete(r->queue);
fail:
    if (r) x70_free(r);
    __sync_lock_release(&starting);
    return EINVAL_REFUSED;
out:
    __sync_lock_release(&starting);
    return 0;
}

/* TEARDOWN: the region stays while the `timer` task may still enter it. */
static int stop(void *context)
{
    x70_timer_stop(context);
    return FM_LifetimeTimer_quiescent() ? 0 : X70_LIFETIME_BUSY;
}

static int claim(void)
{
    u32 i;
    for (i = 0; i < X70_TIMER_SLOTS; ++i) {
        u32 free_slot = 0;
        if (__atomic_compare_exchange_n(&slots[i].claimed, &free_slot, 1u, 0,
                                        __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            return (int)i;
    }
    return -1;
}

static void release(u32 index)
{
    struct slot *slot = &slots[index];
    slot->callback = 0;
    slot->handle = 0;
    slot->generation = (slot->generation + 1) & 0xffffffu;
    __atomic_store_n(&slot->claimed, 0u, __ATOMIC_RELEASE);
}

static int start(struct x70_timer *timer, unsigned int id, unsigned int ms,
                 void (*callback)(void), u32 direct)
{
    int index, status;
    if (x70_lifetime_stopping()) return X70_LIFETIME_STOPPING;
    if (!callback) return EINVAL_REFUSED;
    if (!direct) {
        status = start_runner();
        if (status) return status;
    }
    if (timer->hold <= 0) {
        int hold = x70_lifetime_hold(stop, timer);
        if (hold < 0) return hold;
        timer->hold = hold;
    }
    x70_timer_stop(timer);           /* restarting reuses the entry, not the slot */
    index = claim();
    if (index < 0) {
        __atomic_add_fetch(&FM_LifetimeTimer_refusals, 1u, __ATOMIC_RELAXED);
        return BUSY_REFUSED;
    }
    slots[index].callback = callback;
    slots[index].direct = direct;
    status = software_timer_start(ms ? ms : 1u, id != X70_TIMER_ONESHOT, expire,
                                  &slots[index].handle);
    if (status) {
        release((u32)index);
        return status;
    }
    timer->handle = (unsigned int)index + 1u;
    timer->running = 1;
    return 0;
}

int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms,
                    void (*callback)(void))
{
    return start(timer, id, ms, callback, 0);
}

int FM_LifetimeTimer_startOnTimerTask(struct x70_timer *timer, unsigned int id, unsigned int ms,
                                      void (*callback)(void))
{
    return start(timer, id, ms, callback, 1);
}

int x70_timer_stop(struct x70_timer *timer)
{
    u32 index;
    int status;
    if (!timer->running) return 0;
    timer->running = 0;
    index = timer->handle - 1u;
    if (index >= X70_TIMER_SLOTS) return EINVAL_REFUSED;
    /* A one-shot that fired is already deleted: stock finds no slot with that handle. */
    status = timer_delete_impl(slots[index].handle);
    __atomic_add_fetch(&deletes, 1u, __ATOMIC_ACQ_REL);
    release(index);
    return status;
}

int x70_timer_cancel_stock(int handle)
{
    return timer_delete_impl((unsigned int)handle);
}
