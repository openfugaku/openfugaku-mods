/* One stock one-shot timer serves all work and delayed deadlines. The
 * scheduler state is one session block memory places; the clock, timer and
 * critical section are the services work names. */
#include "fm_work.h"
#include "fm_critical_sections.h"
#include "fm_memory.h"
#include "fm_memory_plan.h"
#include "x70_timer_clock.h"

#ifndef FM_WORK_HOST_TEST
extern const FM_Work __start_fm_work[], __stop_fm_work[];
static const FM_Work *work_first(void) { return __start_fm_work; }
static const FM_Work *work_end(void) { return __stop_fm_work; }
#else
extern FM_Work *FM_Work_hostFirst(void);
extern FM_Work *FM_Work_hostEnd(void);
#define work_first FM_Work_hostFirst
#define work_end FM_Work_hostEnd
#endif

enum timer_kind { TIMER_IDLE, TIMER_WORK, TIMER_BARRIER };
enum barrier_state { BARRIER_UNUSED, BARRIER_REQUESTED, BARRIER_ARMED, BARRIER_PASSED };
enum timer_action { ACTION_NONE, ACTION_STOP, ACTION_START_WORK, ACTION_START_BARRIER };
enum drain_state { DRAIN_WAITING, DRAIN_REGISTERING, DRAIN_READY, DRAIN_REFUSED };

struct FM_WorkState {
    FM_CriticalLock lock;
    FM_TimerClockTimer timer;
    unsigned int timer_kind, timer_deadline;
    unsigned int service_busy, fired;
    unsigned int cancel_pending, cancel_handle;
    unsigned int stopping, active, ever_armed;
    unsigned int barrier, drain_state, phase;
    unsigned int count;
    unsigned int pending[];
};

/* The pointer is written once, before the other core's tasks run, and
 * published through critical-sections. A second core that arrives early
 * leaves its work pending until it is visible. */
static struct FM_WorkState *work_state;
static volatile unsigned int work_initializing;
static const struct FM_WorkWiring *wiring;
/* Read by the X70 startup trace; the scheduler itself uses the block copy. */
static volatile unsigned int drain_state;

static unsigned int index_of(const FM_Work *work)
{
    return (unsigned int)(work - work_first());
}

static volatile unsigned int *work_pending(const FM_Work *work)
{
    return work_state->pending + index_of(work);
}

static volatile unsigned int *work_deadline(const FM_Work *work)
{
    return work_state->pending + work_state->count + index_of(work);
}

static struct FM_WorkState *state(void)
{
    struct FM_WorkState *current = work_state;
    unsigned int n, bytes, i;
    if (current) return current;
    if (__sync_lock_test_and_set(&work_initializing, 1u)) return 0;
    if (!work_state) {
        n = (unsigned int)(work_end() - work_first());
        bytes = (unsigned int)sizeof(struct FM_WorkState) + n * 2u * sizeof(unsigned int);
        {
            /* Held from the first work call to the end of the session: two words per fm_work record. */
            FM_MEMORY_PLAN_ITEMS(pending, "work/state", FM_PLAN_REQUIRED, FM_PLAN_ALL_PHASES, "", FM_PLAN_DEVICE,
                                 sizeof(struct FM_WorkState), 8, 1, "fm_work", sizeof(FM_Work),
                                 2u * sizeof(unsigned int));
            struct FM_MemoryBlock block = FM_PLAN_RESERVE_SESSION_ITEMS(pending, bytes, FM_MEMORY_OTHER_CORE);
            if (block.address) {
                unsigned char *at = block.address;
                for (i = 0; i < bytes; ++i) at[i] = 0;
                current = block.address;
                current->count = n;
                current->phase = FM_PHASE_STARTUP;
                current->drain_state = DRAIN_WAITING;
                drain_state = DRAIN_WAITING;
                FM_Critical_publish();
                work_state = current;
            }
        }
    }
    __sync_lock_release(&work_initializing);
    return work_state;
}

/* The scheduler's lock. Before the block is placed nothing is shared, so the
 * caller takes its own core's critical section instead. */
static unsigned int enter(void)
{
    struct FM_WorkState *current = state();
    return current ? FM_Critical_lock(&current->lock) : FM_Critical_localEnter();
}

static void leave(unsigned int token)
{
    struct FM_WorkState *current = state();
    if (current) FM_Critical_unlock(&current->lock, token);
    else FM_Critical_localLeave(token);
}

void FM_Work_setWiring(const struct FM_WorkWiring *value) { wiring = value; }

/* Called with the scheduler critical section held. */
static int pick_earliest(unsigned int *earliest)
{
    const FM_Work *work;
    int found = 0;
    for (work = work_first(); work != work_end(); ++work) {
        unsigned int deadline;
        if (!*work_pending(work) || work->phase > work_state->phase) continue;
        deadline = *work_deadline(work);
        if (!found || (int)(deadline - *earliest) < 0) {
            *earliest = deadline;
            found = 1;
        }
    }
    return found;
}

/* Decide under the lock. Stock calls are always made after releasing it. */
static enum timer_action decide_action(unsigned int now, unsigned int *delay)
{
    unsigned int earliest = 0;
    int have;
    struct FM_WorkState *s = work_state;
    if (s->stopping) {
        if (s->timer_kind == TIMER_WORK) { s->timer_kind = TIMER_IDLE; return ACTION_STOP; }
        if (s->timer_kind == TIMER_IDLE && s->barrier == BARRIER_REQUESTED) {
            s->timer_kind = TIMER_BARRIER; s->barrier = BARRIER_ARMED;
            return ACTION_START_BARRIER;
        }
        return ACTION_NONE;
    }
    if (s->fired && s->timer_kind == TIMER_WORK) {
        /* A canceled callback can already have been fetched by stock. Stop
         * the current handle before replacing it, even when this callback
         * belongs to an older timer. */
        s->timer_kind = TIMER_IDLE;
        return ACTION_STOP;
    }
    s->fired = 0;
    have = pick_earliest(&earliest);
    if (s->timer_kind == TIMER_WORK && (!have || (int)(earliest - s->timer_deadline) < 0)) {
        s->timer_kind = TIMER_IDLE;
        return ACTION_STOP;
    }
    if (s->timer_kind == TIMER_IDLE && have) {
        int remaining = (int)(earliest - now);
        *delay = remaining <= 0 ? 0 : (unsigned int)remaining;
        s->timer_kind = TIMER_WORK;
        s->timer_deadline = earliest;
        s->ever_armed = 1;
        return ACTION_START_WORK;
    }
    return ACTION_NONE;
}

static void tick(void);
static void barrier_tick(void);

static int apply_action(enum timer_action action, unsigned int delay)
{
    struct FM_WorkState *s = work_state;
    if (action == ACTION_STOP) {
        int status;
        if (s->cancel_pending) status = FM_TimerClock_cancel(s->cancel_handle);
        else {
            s->cancel_handle = s->timer.handle;
            status = FM_TimerClock_stop(&s->timer);
        }
        s->cancel_pending = status != 0;
        return status;
    }
    return FM_TimerClock_start(&s->timer, delay,
                               action == ACTION_START_WORK ? tick : barrier_tick);
}

/* One caller owns timer start/stop and rechecks pending work after each call. */
static int service(void)
{
    int result = 0;
    unsigned int token = enter();
    struct FM_WorkState *s = work_state;
    if (!s || s->service_busy || (!s->stopping && s->drain_state != DRAIN_READY)) {
        leave(token);
        return 0;
    }
    s->service_busy = 1;
    leave(token);
    for (;;) {
        unsigned int now = FM_TimerClock_milliseconds(), delay = 0;
        enum timer_action action;
        int status;
        token = enter();
        s = work_state;
        action = decide_action(now, &delay);
        if (action == ACTION_NONE) {
            s->service_busy = 0;
            leave(token);
            return result;
        }
        leave(token);
        status = apply_action(action, delay);
        if (!status && action == ACTION_STOP) {
            /* No replacement can be armed until this owner decides again. */
            token = enter();
            work_state->fired = 0;
            leave(token);
        }
        if (status) {
            token = enter();
            s = work_state;
            if (action == ACTION_STOP) s->timer_kind = TIMER_WORK;
            if (action == ACTION_START_WORK && s->timer_kind == TIMER_WORK) s->timer_kind = TIMER_IDLE;
            if (action == ACTION_START_BARRIER && s->barrier == BARRIER_ARMED) {
                s->timer_kind = TIMER_IDLE;
                s->barrier = BARRIER_REQUESTED;
            }
            s->service_busy = 0;
            leave(token);
            return status < 0 ? status : -status;
        }
    }
}

static void tick(void)
{
    const FM_Work *work;
    unsigned int now, token = enter();
    struct FM_WorkState *s = work_state;
    s->fired = 1;
    ++s->active;
    leave(token);
    now = FM_TimerClock_milliseconds();
    for (work = work_first(); work != work_end(); ++work) {
        int run = 0;
        token = enter();
        s = work_state;
        if (!s->stopping && *work_pending(work) && work->phase <= s->phase &&
            (int)(now - *work_deadline(work)) >= 0) {
            *work_pending(work) = 0; /* a schedule from run creates a new pending run */
            run = 1;
        }
        leave(token);
        if (run) {
            ++work->counters->calls;
            work->run();
        }
    }
    token = enter();
    --work_state->active;
    leave(token);
    (void)service();
}

static void barrier_tick(void)
{
    unsigned int token = enter();
    work_state->timer_kind = TIMER_IDLE;
    leave(token);
    /* This is the callback's last shared-state store. The barrier runs on
     * the same stock timer task, after every previously fetched callback.
     * TEARDOWN is repeated until this publication; the lifetime protocol
     * accepts the callback's return-instruction window. */
    FM_Critical_publish();
    work_state->barrier = BARRIER_PASSED;
}

static int schedule(const FM_Work *work, unsigned int ms, int replace,
                    const unsigned int *owner_state, unsigned int expected)
{
    unsigned int now = 0, token;
    int result, fresh, early;
    struct FM_WorkState *s;
    if (!work || ms > 0x7fffffffu) return -22;
    if (!state()) return -12;
    for (;;) {
        /* Stock's clock runs only from the main phase. Phase only advances, so
         * a clock read taken in the main phase stays valid under the lock. */
        early = work_state->phase < FM_PHASE_MAIN;
        if (!early) now = FM_TimerClock_milliseconds();
        token = enter();
        s = work_state;
        if (!early || s->phase < FM_PHASE_MAIN) break;
        leave(token); /* the main phase arrived: read the clock */
    }
    if ((owner_state && *owner_state != expected) ||
        s->drain_state == DRAIN_REFUSED || s->stopping ||
        (wiring && wiring->stopping && wiring->stopping())) {
        leave(token);
        return -16;
    }
    fresh = !*work_pending(work);
    if (fresh || replace) {
        /* Before the main phase a deadline counts from the main phase's
         * arrival; FM_Work_phaseArrived adds that time. */
        *work_deadline(work) = now + ms;
        *work_pending(work) = 1;
    }
    /* The stock timer belongs to the main phase: earlier, work stays pending
     * and FM_Work_phaseArrived arms it. Load-phase checks rely on this. */
    if (early) {
        leave(token);
        return fresh;
    }
    leave(token);
    result = service();
    return result ? result : fresh;
}

int FM_Work_schedule(const FM_Work *work) { return schedule(work, 0, 0, 0, 0); }
int FM_Work_scheduleAfter(const FM_Work *work, unsigned int ms) { return schedule(work, ms, 1, 0, 0); }

void FM_Work_cancel(const FM_Work *work)
{
    unsigned int token;
    struct FM_WorkState *s = state();
    if (!work || !s) return;
    token = enter();
    *work_pending(work) = 0;
    leave(token);
    (void)service();
}

static int work_quiesce(void *unused)
{
    const FM_Work *work;
    unsigned int token;
    int busy;
    struct FM_WorkState *s = state();
    (void)unused;
    if (!s) return 1;
    token = enter();
    s = work_state;
    if (!s->stopping) {
        s->stopping = 1;
        for (work = work_first(); work != work_end(); ++work) *work_pending(work) = 0;
        s->barrier = s->ever_armed ? BARRIER_REQUESTED : BARRIER_PASSED;
    }
    leave(token);
    (void)service();
    token = enter();
    s = work_state;
    busy = s->barrier != BARRIER_PASSED || s->service_busy || s->active || s->timer_kind;
    leave(token);
    /* A one-shot timer that fired stays created in stock's timer list, which
     * keeps writing its links, until it is stopped. The barrier timer is the
     * one service never stops: once it has passed, nothing else can use it.
     * A stop that stock refuses keeps its handle for the next pass. */
    if (!busy && (s->timer.running || s->cancel_pending))
        busy = apply_action(ACTION_STOP, 0) != 0;
    return busy;
}

int FM_Work_ready(void)
{
    unsigned int token;
    int ready;
    struct FM_WorkState *s = state();
    if (!s) return 0;
    token = enter();
    ready = work_state->drain_state == DRAIN_READY;
    leave(token);
    return ready;
}

int FM_Work_prepare(void)
{
    unsigned int token;
    int ready;
    struct FM_WorkState *s = state();
    if (!s) return 0;
    token = enter();
    s = work_state;
    if (s->drain_state != DRAIN_WAITING) {
        ready = s->drain_state == DRAIN_READY;
        leave(token);
        return ready;
    }
    s->drain_state = DRAIN_REGISTERING;
    drain_state = DRAIN_REGISTERING;
    leave(token);
    ready = wiring && wiring->registerDrain &&
            wiring->registerDrain(work_quiesce, 0) == 0;
    token = enter();
    work_state->drain_state = ready ? DRAIN_READY : DRAIN_REFUSED;
    drain_state = work_state->drain_state;
    leave(token);
    return ready;
}

/* A boot event fired: work that waited for its phase may run. */
void FM_Work_phaseArrived(unsigned int arrived)
{
    const FM_Work *work;
    unsigned int now = 0, token;
    struct FM_WorkState *s = state();
    if (!s) return;
    if (arrived >= FM_PHASE_MAIN) now = FM_TimerClock_milliseconds();
    token = enter();
    s = work_state;
    if (s->phase < FM_PHASE_MAIN && arrived >= FM_PHASE_MAIN) {
        /* Work scheduled before the clock ran holds a delay, not a deadline. */
        for (work = work_first(); work != work_end(); ++work)
            if (*work_pending(work)) *work_deadline(work) += now;
    }
    if (arrived > s->phase) s->phase = arrived;
    leave(token);
    (void)service();
}

#ifndef FM_WORK_HOST_TEST
static void screen_on_arrived(void)
{
    if (FM_Work_prepare()) FM_Work_phaseArrived(FM_PHASE_MAIN);
}
static void background_arrived(void) { FM_Work_phaseArrived(FM_PHASE_OVERLAYS); }
FM_ON(FM_BootScreenOn, screen_on_arrived);
FM_ON(FM_BootBackground, background_arrived);
#endif
