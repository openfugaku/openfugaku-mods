/* Host checks for work merging, requeue, phase gating, cancellation and
 * teardown. Each scenario runs in its own process: the scheduler keeps one
 * block for the region's lifetime. */
#include "fm_work.h"

#include <assert.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "fake.h"

#define WORK_COUNT 6

static FM_Work works[WORK_COUNT];
#define ordinary_work works[0]
#define requeue_work works[1]
#define blocked_work works[2]
#define delayed_a_work works[3]
#define delayed_b_work works[4]
#define later_work works[5]

static pthread_mutex_t gate_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t launch_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gate_cond = PTHREAD_COND_INITIALIZER;
static pthread_cond_t launch_cond = PTHREAD_COND_INITIALIZER;
static unsigned int stopping;
static int drain_error;
static unsigned int drain_registrations;
static FM_WorkDrain drain;
static unsigned int run_count, requeue_once;
static unsigned int delayed_a_runs, delayed_b_runs, blocked_runs, later_runs;
static unsigned int blocked_started, blocked_release;
static int schedule_results[2];
static unsigned int launch_waiters, parallel_distinct;

FM_Work *FM_Work_hostFirst(void) { return works; }
FM_Work *FM_Work_hostEnd(void) { return works + WORK_COUNT; }
/* Delivered to the scheduler by the boot events; the test delivers it here. */
void FM_Work_phaseArrived(unsigned int arrived);

static int register_drain(FM_WorkDrain callback, void *context)
{
    (void)context;
    drain = callback;
    ++drain_registrations;
    return drain_error;
}

static int stopping_now(void) { return (int)stopping; }

static const struct FM_WorkWiring wiring = {register_drain, stopping_now};

static void ordinary_run(void) { ++run_count; }
static void requeue_run(void)
{
    ++run_count;
    if (requeue_once) {
        requeue_once = 0;
        assert(FM_Work_schedule(&requeue_work) == 1);
    }
}
static void blocked_run(void)
{
    pthread_mutex_lock(&gate_lock);
    blocked_started = 1;
    pthread_cond_broadcast(&gate_cond);
    while (!blocked_release) pthread_cond_wait(&gate_cond, &gate_lock);
    pthread_mutex_unlock(&gate_lock);
    ++blocked_runs;
}
static void delayed_a_run(void) { ++delayed_a_runs; }
static void delayed_b_run(void) { ++delayed_b_runs; }
static void later_run(void) { ++later_runs; }

static void initialize_work(void)
{
    static FM_EventCounters counters[WORK_COUNT];
    void (*runs[])(void) = {ordinary_run, requeue_run, blocked_run, delayed_a_run,
                            delayed_b_run, later_run};
    unsigned int phases[] = {FM_PHASE_STARTUP, FM_PHASE_STARTUP, FM_PHASE_STARTUP,
                             FM_PHASE_STARTUP, FM_PHASE_STARTUP, FM_PHASE_OVERLAYS};
    unsigned int i;
    for (i = 0; i < WORK_COUNT; ++i)
        works[i] = (FM_Work){runs[i], &counters[i], "test", phases[i]};
}

static void *schedule_together(void *opaque)
{
    intptr_t index = (intptr_t)opaque;
    pthread_mutex_lock(&launch_lock);
    ++launch_waiters;
    if (launch_waiters == 3) pthread_cond_broadcast(&launch_cond);
    while (launch_waiters < 3) pthread_cond_wait(&launch_cond, &launch_lock);
    pthread_mutex_unlock(&launch_lock);
    schedule_results[index] = FM_Work_schedule(parallel_distinct && index ? &delayed_a_work : &ordinary_work);
    return NULL;
}

static void *fire_timer(void *unused)
{
    (void)unused;
    fake_fire();
    return NULL;
}

static void test_simultaneous_schedule_merges(void)
{
    pthread_t threads[2];
    assert(pthread_create(&threads[0], NULL, schedule_together, (void *)(intptr_t)0) == 0);
    assert(pthread_create(&threads[1], NULL, schedule_together, (void *)(intptr_t)1) == 0);
    pthread_mutex_lock(&launch_lock);
    ++launch_waiters;
    if (launch_waiters == 3) pthread_cond_broadcast(&launch_cond);
    while (launch_waiters < 3) pthread_cond_wait(&launch_cond, &launch_lock);
    pthread_mutex_unlock(&launch_lock);
    pthread_join(threads[0], NULL);
    pthread_join(threads[1], NULL);
    assert(schedule_results[0] + schedule_results[1] == 1);
    assert((schedule_results[0] == 0 || schedule_results[0] == 1) &&
           (schedule_results[1] == 0 || schedule_results[1] == 1));
    assert(fake_timer_starts == 1 && fake_armed && fake_last_ms == 0);
    fake_advance(1);
    fake_fire();
    assert(run_count == 1);
}

static void test_simultaneous_distinct_work(void)
{
    pthread_t threads[2];
    parallel_distinct = 1;
    assert(pthread_create(&threads[0], NULL, schedule_together, (void *)(intptr_t)0) == 0);
    assert(pthread_create(&threads[1], NULL, schedule_together, (void *)(intptr_t)1) == 0);
    pthread_mutex_lock(&launch_lock);
    ++launch_waiters;
    if (launch_waiters == 3) pthread_cond_broadcast(&launch_cond);
    while (launch_waiters < 3) pthread_cond_wait(&launch_cond, &launch_lock);
    pthread_mutex_unlock(&launch_lock);
    pthread_join(threads[0], NULL);
    pthread_join(threads[1], NULL);
    assert(schedule_results[0] == 1 && schedule_results[1] == 1);
    assert(fake_timer_starts == 1 && fake_armed && fake_last_ms == 0);
    fake_advance(1);
    fake_fire();
    assert(run_count == 1 && delayed_a_runs == 1 && !fake_armed);
}

static void test_schedule_from_run_requeues_once(void)
{
    requeue_once = 1;
    assert(FM_Work_schedule(&requeue_work) == 1);
    fake_advance(1);
    fake_fire();
    assert(run_count == 1);
    assert(fake_timer_starts == 2 && fake_armed);
    fake_advance(1);
    fake_fire();
    assert(run_count == 2);
    assert(!fake_armed);
}

static void test_cancel_before_drain(void)
{
    assert(FM_Work_schedule(&ordinary_work) == 1);
    assert(fake_armed);
    FM_Work_cancel(&ordinary_work);
    assert(fake_timer_stops == 1 && !fake_armed);
    /* Exercise a callback already fetched by the timer task before cancel. */
    fake_advance(1);
    fake_fire();
    assert(run_count == 0);
}

static void test_earlier_deadline_rearms_shared_timer(void)
{
    assert(FM_Work_scheduleAfter(&delayed_a_work, 10) == 1);
    assert(fake_timer_starts == 1 && fake_last_ms == 10 && fake_armed);
    assert(FM_Work_scheduleAfter(&delayed_b_work, 20) == 1);
    assert(fake_timer_starts == 1); /* later work shares the existing deadline */
    assert(FM_Work_scheduleAfter(&delayed_b_work, 1) == 0);
    assert(fake_timer_stops == 1 && fake_timer_starts == 2 && fake_last_ms == 1 && fake_armed);
    fake_advance(1);
    fake_fire();
    assert(delayed_a_runs == 0 && delayed_b_runs == 1);
    assert(fake_timer_starts == 3 && fake_last_ms == 9 && fake_armed);
    fake_advance(9);
    fake_fire();
    assert(delayed_a_runs == 1 && delayed_b_runs == 1);
    assert(!fake_armed);
}

static void test_phase_gates_work(void)
{
    assert(FM_Work_schedule(&later_work) == 1);
    assert(!fake_armed); /* the overlay phase has not arrived */
    FM_Work_phaseArrived(FM_PHASE_OVERLAYS);
    assert(fake_armed && fake_last_ms == 0);
    fake_fire();
    assert(later_runs == 1);
}

static void test_timer_start_failure_keeps_work_retryable(void)
{
    fake_start_error = -5;
    assert(FM_Work_schedule(&ordinary_work) == -5);
    assert(fake_timer_starts == 1 && !fake_armed);
    fake_start_error = 0;
    assert(FM_Work_schedule(&ordinary_work) == 0); /* existing pending run is retried */
    assert(fake_timer_starts == 2 && fake_armed);
    fake_advance(1);
    fake_fire();
    assert(run_count == 1);
}

static void test_timer_stop_failure_does_not_run_canceled_work(void)
{
    assert(FM_Work_schedule(&ordinary_work) == 1);
    fake_stop_error = -5;
    FM_Work_cancel(&ordinary_work);
    assert(fake_timer_stops == 1 && fake_armed); /* stale stock callback remains possible */
    fake_advance(1);
    fake_fire();
    assert(run_count == 0);
    fake_stop_error = 0;
    assert(FM_Work_schedule(&ordinary_work) == 1);
    assert(fake_armed);
    fake_advance(1);
    fake_fire();
    assert(run_count == 1 && !fake_armed);
}

static void test_quiesce_waits_for_active_callback_barrier(void)
{
    pthread_t thread;
    assert(FM_Work_schedule(&blocked_work) == 1);
    fake_advance(1);
    assert(pthread_create(&thread, NULL, fire_timer, NULL) == 0);
    pthread_mutex_lock(&gate_lock);
    while (!blocked_started) pthread_cond_wait(&gate_cond, &gate_lock);
    pthread_mutex_unlock(&gate_lock);

    assert(FM_Work_schedule(&ordinary_work) == 1);
    assert(drain(NULL) != 0);
    assert(FM_Work_schedule(&ordinary_work) < 0);
    pthread_mutex_lock(&gate_lock);
    blocked_release = 1;
    pthread_cond_broadcast(&gate_cond);
    pthread_mutex_unlock(&gate_lock);
    pthread_join(thread, NULL);

    assert(fake_armed); /* quiesce's zero-delay timer barrier */
    fake_advance(1);
    fake_fire();
    assert(drain(NULL) == 0);
    assert(run_count == 0); /* pending ordinary work was canceled */
    assert(blocked_runs == 1);
    assert(!fake_armed);
    assert(!fake_created); /* the fired barrier timer is deleted too */
}

/* The timer-clock unit owns the stock timer call, so lifetime no longer stops
 * it. Teardown must stop the scheduler's timer itself; until it does, a
 * scheduled callback can still reach the region. */
static void test_teardown_stops_timer_and_blocks_runs(void)
{
    FM_TimerClockCallback stale;
    assert(FM_Work_schedule(&delayed_a_work) == 1);
    assert(fake_armed);
    stale = fake_callback();
    assert(stale);

    fake_stop_error = -5;
    assert(drain(NULL) != 0);
    assert(fake_armed); /* the region stays held while the timer survives */

    fake_stop_error = 0;
    assert(drain(NULL) != 0); /* the barrier is armed after the stop */
    assert(fake_armed);
    fake_advance(1);
    fake_fire();
    /* Stock refuses to delete the fired barrier timer: every pass stays busy. */
    fake_stop_error = -5;
    assert(drain(NULL) != 0 && drain(NULL) != 0);
    assert(fake_created == 1);
    fake_stop_error = 0;
    assert(drain(NULL) == 0);
    assert(!fake_armed && !fake_created);
    assert(drain(NULL) == 0 && !fake_created);

    /* Even a fetched work callback cannot run the canceled item now. */
    stale();
    assert(delayed_a_runs == 0);
    assert(!fake_armed);
    assert(!fake_created);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    FM_Work_setWiring(&wiring);
    if (!strcmp(argv[1], "drain-refused")) {
        drain_error = -22;
        assert(!FM_Work_prepare() && !FM_Work_ready());
        assert(!FM_Work_prepare() && drain_registrations == 1);
        initialize_work();
        assert(FM_Work_schedule(&ordinary_work) < 0 && !fake_armed);
        return 0;
    }
    assert(FM_Work_prepare() && FM_Work_ready());
    assert(FM_Work_prepare() && drain_registrations == 1);
    initialize_work();
    FM_Work_phaseArrived(FM_PHASE_MAIN);
    if (!strcmp(argv[1], "merge")) test_simultaneous_schedule_merges();
    else if (!strcmp(argv[1], "distinct")) test_simultaneous_distinct_work();
    else if (!strcmp(argv[1], "requeue")) test_schedule_from_run_requeues_once();
    else if (!strcmp(argv[1], "cancel")) test_cancel_before_drain();
    else if (!strcmp(argv[1], "deadlines")) test_earlier_deadline_rearms_shared_timer();
    else if (!strcmp(argv[1], "phase")) test_phase_gates_work();
    else if (!strcmp(argv[1], "start-failure")) test_timer_start_failure_keeps_work_retryable();
    else if (!strcmp(argv[1], "stop-failure")) test_timer_stop_failure_does_not_run_canceled_work();
    else if (!strcmp(argv[1], "quiesce")) test_quiesce_waits_for_active_callback_barrier();
    else if (!strcmp(argv[1], "teardown")) test_teardown_stops_timer_and_blocks_runs();
    else abort();
    return 0;
}
