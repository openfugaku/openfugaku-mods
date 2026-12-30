/* lib/lifetime's AArch64 timer slots and timer-task guard against stub stock
 * timers: one slot per running timer, a refusal counted when the pool is full,
 * a stopped timer's queued expiry dropped by its generation, the delete
 * barrier behind FM_LifetimeTimer_quiescent, and the guard's trip, restore,
 * release and stop. */
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

#define X70_SHARED
int x70_lifetime_stopping(void);
#include "../arch/aarch64/timer.c"
#include "../arch/aarch64/guard.c"

/* Stock timers: each start takes the next handle; a one-shot ends when it fires. */
#define STOCK_TIMERS 512u
static struct {
    void (*callback)(uint32_t);
    uint32_t periodic;
    int live;
} stock[STOCK_TIMERS + 1];
static uint32_t last_handle;
static int start_fails, stopping;

int32_t software_timer_start(uint32_t ms, uint32_t periodic, void (*callback)(uint32_t), uint32_t *handle)
{
    assert(ms);
    if (start_fails || last_handle == STOCK_TIMERS) return -1;
    *handle = ++last_handle;
    stock[*handle].callback = callback;
    stock[*handle].periodic = periodic;
    stock[*handle].live = 1;
    return 0;
}

int32_t timer_delete_impl(uint32_t handle)
{
    if (!handle || handle > STOCK_TIMERS || !stock[handle].live) return -1;
    stock[handle].live = 0;
    return 0;
}

/* The `timer` task calls a live stock timer. */
static void fire(uint32_t handle)
{
    assert(stock[handle].live);
    if (!stock[handle].periodic) stock[handle].live = 0;
    stock[handle].callback(handle);
}

/* Only queued (non-direct) timers use these; the checks below start direct ones. */
uint32_t tx_queue_create_checked(void *q, const char *n, uint32_t w, void *a, uint32_t b, uint32_t c)
{ (void)q; (void)n; (void)w; (void)a; (void)b; (void)c; return 1; }
uint32_t tx_queue_send(void *q, void *m, uint32_t w) { (void)q; (void)m; (void)w; return 0; }
uint32_t tx_queue_receive(void *q, void *d, uint32_t w) { (void)q; (void)d; (void)w; return 1; }
uint32_t tx_queue_delete(void *q) { (void)q; return 0; }
uint32_t tx_thread_create(void *t, const char *n, void (*e)(uint32_t), uint32_t i, void *s, uint32_t b,
                          uint32_t p, uint32_t q, uint32_t l, uint32_t a)
{ (void)t; (void)n; (void)e; (void)i; (void)s; (void)b; (void)p; (void)q; (void)l; (void)a; return 1; }
uint32_t tx_thread_terminate(void *t) { (void)t; return 0; }
uint32_t tx_thread_delete(void *t) { (void)t; return 0; }
int x70_stock_task_start(void (*e)(unsigned long long), unsigned long long a, void *s, unsigned int b, unsigned int p)
{ (void)e; (void)a; (void)s; (void)b; (void)p; return -1; }
void x70_stock_task_stop(int id) { (void)id; }

static int holds;
int x70_lifetime_hold(x70_lifetime_stop stop, void *context) { (void)stop; (void)context; return ++holds; }
void x70_lifetime_release(int handle) { (void)handle; }
int x70_lifetime_stopping(void) { return stopping; }
void *x70_calloc(unsigned int count, unsigned int size) { return calloc(count, size); }
void x70_free(void *block) { free(block); }

static unsigned int calls;
static void count(void) { ++calls; }

static uint32_t stock_handle(const struct x70_timer *timer) { return slots[timer->handle - 1u].handle; }

/* Settle the delete barrier: ask, fire the one-shot it starts, ask again. */
static void settle(void)
{
    if (FM_LifetimeTimer_quiescent()) return;
    assert(barrier_pending);
    uint32_t handle = last_handle;
    assert(stock[handle].callback == barrier);
    assert(!FM_LifetimeTimer_quiescent() && last_handle == handle);   /* one barrier at a time */
    fire(handle);
    assert(FM_LifetimeTimer_quiescent());
}

static void slots_and_generations(void)
{
    struct x70_timer timer = {0};
    assert(FM_LifetimeTimer_startOnTimerTask(&timer, X70_TIMER_PERIODIC, 10, count) == 0);
    uint32_t handle = stock_handle(&timer), index = timer.handle - 1u;
    fire(handle);
    fire(handle);
    assert(calls == 2);

    /* Restarting reuses the timer's slot and deletes its stock timer. */
    assert(FM_LifetimeTimer_startOnTimerTask(&timer, X70_TIMER_ONESHOT, 10, count) == 0);
    assert(!stock[handle].live && timer.handle - 1u == index);
    handle = stock_handle(&timer);
    fire(handle);
    assert(calls == 3);

    /* An expiry posted before the stop names the old generation and runs nothing. */
    uint32_t posted = index | (slots[index].generation & 0xffffffu) << 8;
    run(posted);
    assert(calls == 4);
    assert(x70_timer_stop(&timer) != 0);              /* the one-shot already ended at stock */
    assert(!timer.running && !slots[index].claimed);
    run(posted);
    expire(handle);                                   /* stock still holding the old handle */
    assert(calls == 4);
    assert(x70_timer_stop(&timer) == 0);              /* stopping twice is harmless */
    settle();
}

static void pool_refusal(void)
{
    static struct x70_timer timers[X70_TIMER_SLOTS + 1];
    for (unsigned int i = 0; i < X70_TIMER_SLOTS; ++i)
        assert(FM_LifetimeTimer_startOnTimerTask(&timers[i], X70_TIMER_PERIODIC, 5, count) == 0);
    assert(FM_LifetimeTimer_startOnTimerTask(&timers[X70_TIMER_SLOTS], X70_TIMER_PERIODIC, 5, count) == BUSY_REFUSED);
    assert(FM_LifetimeTimer_refusals == 1 && !timers[X70_TIMER_SLOTS].running);
    assert(x70_timer_stop(&timers[3]) == 0);
    assert(FM_LifetimeTimer_startOnTimerTask(&timers[X70_TIMER_SLOTS], X70_TIMER_PERIODIC, 5, count) == 0);
    assert(timers[X70_TIMER_SLOTS].handle == 4u);     /* the freed slot */
    for (unsigned int i = 0; i <= X70_TIMER_SLOTS; ++i)
        assert(x70_timer_stop(&timers[i]) == 0);
    for (unsigned int i = 0; i < X70_TIMER_SLOTS; ++i)
        assert(!slots[i].claimed);
    settle();
}

static void refusals(void)
{
    struct x70_timer timer = {0};
    assert(FM_LifetimeTimer_startOnTimerTask(&timer, X70_TIMER_PERIODIC, 5, 0) == EINVAL_REFUSED);
    start_fails = 1;
    assert(FM_LifetimeTimer_startOnTimerTask(&timer, X70_TIMER_PERIODIC, 5, count) == -1);
    for (unsigned int i = 0; i < X70_TIMER_SLOTS; ++i)
        assert(!slots[i].claimed);                    /* the slot went back */
    /* A delete with no stock timer free for the barrier asks again next time. */
    struct x70_timer other = {0};
    start_fails = 0;
    assert(FM_LifetimeTimer_startOnTimerTask(&other, X70_TIMER_PERIODIC, 5, count) == 0);
    assert(x70_timer_stop(&other) == 0);
    start_fails = 1;
    assert(!FM_LifetimeTimer_quiescent() && !barrier_pending);
    start_fails = 0;
    settle();
    stopping = 1;
    assert(FM_LifetimeTimer_startOnTimerTask(&timer, X70_TIMER_PERIODIC, 5, count) == X70_LIFETIME_STOPPING);
    stopping = 0;
}

enum { STOCK = 0x11111111u, HOOKED = 0x22222222u, OTHER = 0x33333333u };
static unsigned int site, moved;
static volatile unsigned int heartbeat, released;
static unsigned int stuck_calls, last_periods;
static void stuck(struct FM_TimerGuard *guard, unsigned int periods)
{
    assert(guard->tripped);
    ++stuck_calls;
    last_periods = periods;
}

static void guard_trips(void)
{
    struct FM_TimerGuardWord words[2] = {
        {(uint64_t)(uintptr_t)&site, STOCK, HOOKED},
        {(uint64_t)(uintptr_t)&moved, STOCK, HOOKED},   /* another writer changed it: left alone */
    };
    struct FM_TimerGuard guard = {
        .heartbeat = &heartbeat, .release = &released, .words = words, .wordCount = 2,
        .periodMs = 10, .stalePeriods = 3, .stuck = stuck,
    }, other = guard, bad = guard;
    bad.stalePeriods = 0;
    assert(FM_TimerGuard_start(&bad) == EINVAL_REFUSED);
    site = HOOKED;
    moved = OTHER;
    assert(FM_TimerGuard_start(&guard) == 0);
    assert(FM_TimerGuard_start(&other) == BUSY_REFUSED);
    uint32_t handle = slots[timer.handle - 1u].handle;

    for (int i = 0; i < 6; ++i) fire(handle);         /* idle: heartbeat 0 */
    heartbeat = 7;
    fire(handle);                                     /* the first sample of 7 */
    fire(handle);
    fire(handle);
    heartbeat = 8;                                    /* progress resets the count */
    fire(handle);
    fire(handle);
    fire(handle);
    assert(!guard.tripped && site == HOOKED && !released);
    fire(handle);                                     /* the third stale sample */
    assert(guard.tripped && released == 1 && site == STOCK && moved == OTHER);
    assert(guard.restored == 1 && FM_TimerGuard_report.trips == 1 && FM_TimerGuard_report.restored == 1);
    assert(stuck_calls == 1 && last_periods == 0);
    fire(handle);
    assert(stuck_calls == 2 && last_periods == 1 && FM_TimerGuard_report.trips == 1);

    /* Stop: busy until the delete barrier has run, then another guard may start. */
    assert(FM_TimerGuard_stop(&guard) == FM_TimerGuard_BUSY);
    assert(!stock[handle].live);
    fire(last_handle);
    assert(FM_TimerGuard_stop(&guard) == 0);
    assert(FM_TimerGuard_start(&other) == 0 && !other.tripped);
    assert(FM_TimerGuard_stop(&other) == FM_TimerGuard_BUSY);
    settle();
    assert(FM_TimerGuard_stop(&other) == 0);
}

int main(void)
{
    slots_and_generations();
    pool_refusal();
    refusals();
    guard_trips();
    return 0;
}
