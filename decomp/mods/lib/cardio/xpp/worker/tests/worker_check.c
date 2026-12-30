#include <assert.h>
#include <pthread.h>
#include "fm_camera_state.h"
#include "fm_tasks.h"
#include "fm_cardio_xpp_state.h"
#include "x70_lifetime.h"

/* Execute the real entry. The fake native park schedules producer, media
 * callback and teardown interleavings while that entry is asleep. Native
 * notifications retain a count before park, as the XPP provider requires. */
static FM_CameraStateSnapshot snapshot;
static FM_TaskId worker;
static _Thread_local FM_TaskId current_task;
static struct x70_lifetime_drain *drainer;
static void (*entry)(void *);
static void *entry_context;
static int idle = 1, notifications, retained_wakes, drains, parks;
static unsigned int now, next_delay;
static int wake_during_drain, stopping;
static struct x70_timer *deadline_timer;
static void (*deadline_callback)(void);
static void (*native_timer_callback)(void), (*barrier_callback)(void);
static int timer_starts, timer_stops, native_timer_live;
static int timer_start_error, timer_stop_error;
static int barrier_starts;
#ifndef FM_WORKER_TEST_STALE_DEADLINE
static pthread_t timer_thread;
static pthread_mutex_t timer_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t timer_condition = PTHREAD_COND_INITIALIZER;
static int deadline_held, deadline_release;
static _Thread_local int hold_deadline_wake;
#endif

extern volatile unsigned int FM_cardio_worker_parked;
extern volatile unsigned int FM_cardio_worker_deadline_arms, FM_cardio_worker_deadline_wakes;
extern volatile int FM_cardio_worker_error, FM_cardio_worker_timer_error;

#if defined(__APPLE__)
extern const FM_Subscriber subscribers[] __asm__("section$start$__DATA$__x70_ev");
#else
#define subscribers __start_fm_ev_FM_CameraStateChanged
#endif

FM_CameraStateSnapshot FM_CameraState_read(void) { return snapshot; }
int x70_lifetime_stopping(void) { return stopping; }
int dispatch_elapsed_milliseconds(int start) { return (int)(now - (unsigned int)start); }

int x70_lifetime_drain_register(struct x70_lifetime_drain *drain)
{
    assert(!drainer && drain->drain);
    drainer = drain;
    return 0;
}

bool FM_Tasks_start(const struct FM_TaskConfig *config, FM_TaskId *task)
{
    assert(drainer && !worker && config->entry && config->stack);
    assert(config->stack_bytes == 8192 && config->priority == 10 && config->cores == 1);
    entry = config->entry;
    entry_context = config->context;
    worker = 250;
    *task = worker;
    return true;
}

bool FM_Tasks_wake(FM_TaskId task)
{
    assert(task == worker);
    ++notifications;
    ++retained_wakes;
#ifndef FM_WORKER_TEST_STALE_DEADLINE
    if (hold_deadline_wake) {
        /* The native wake has reached the worker, but the TIMER callback
         * remains on the other core's stack until the test releases it. */
        assert(!pthread_mutex_lock(&timer_mutex));
        deadline_held = 1;
        assert(!pthread_cond_broadcast(&timer_condition));
        while (!deadline_release)
            assert(!pthread_cond_wait(&timer_condition, &timer_mutex));
        assert(!pthread_mutex_unlock(&timer_mutex));
    }
#endif
    return true;
}

bool FM_Tasks_current(struct FM_TaskRunning *out)
{
    out->core = 0;
    out->task = current_task;
    return true;
}

int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int milliseconds,
                    void (*callback)(void))
{
    assert(current_task == worker && id == X70_TIMER_ONESHOT && milliseconds && callback);
    assert(!native_timer_live && (!deadline_timer || deadline_timer == timer));
    deadline_timer = timer;
    if (!deadline_callback) deadline_callback = callback;
    if (callback != deadline_callback) {
        assert(milliseconds == 1 && (!barrier_callback || barrier_callback == callback));
        barrier_callback = callback;
        ++barrier_starts;
    }
    ++timer_starts;
    if (timer_start_error) {
        timer->running = 0;
        return timer_start_error;
    }
    timer->hold = 7;
    timer->handle = (unsigned int)timer_starts;
    timer->running = 1;
    native_timer_live = 1;
    native_timer_callback = callback;
    return 0;
}

int x70_timer_stop(struct x70_timer *timer)
{
    assert(current_task == worker && timer == deadline_timer);
    if (!timer->running) return 0;
    ++timer_stops;
    timer->running = 0; /* The real lifetime wrapper clears this before cancel. */
    if (timer_stop_error) return timer_stop_error;
    native_timer_live = 0;
    return 0;
}

void FM_CardioWorker_drain(void)
{
    assert(FM_CardioWorker_owner());
    ++drains;
    if (wake_during_drain) {
        wake_during_drain = 0;
        /* A completion notifies between the last drain and native park. */
        current_task = 0;
        FM_CardioWorker_wake();
        current_task = worker;
    }
}
int FM_CardioWorker_idle(void) { return idle; }
unsigned int FM_CardioWorker_next_wake_ms(void) { return next_delay; }

static void fire_deadline(void)
{
    int before = drains;
    assert(native_timer_live && deadline_timer->running && native_timer_callback == deadline_callback);
    native_timer_live = 0;
    deadline_callback();
    assert(drains == before); /* A software-timer callback cannot run Cardio. */
}

#ifndef FM_WORKER_TEST_STALE_DEADLINE
static void *hold_deadline(void *unused)
{
    (void)unused;
    hold_deadline_wake = 1;
    deadline_callback();
    return NULL;
}
#endif

bool FM_Tasks_park(FM_TaskId task, uint32_t milliseconds)
{
    int before;
    assert(task == worker && current_task == worker && milliseconds == 0);
    /* This assertion fails on the previous worker, whose successful park
     * never published its safe-point flag. No test sets that flag for it. */
    assert(FM_cardio_worker_parked);
    current_task = 0;
    switch (parks++) {
    case 0:
        assert(drains == 1 && timer_starts == 0 && FM_CardioWorker_ready());
        idle = 0;
        next_delay = 5000;
        for (int i = 0; i < 100; ++i) FM_CardioWorker_wake();
        assert(notifications == 1 && retained_wakes == 1);
        break;
    case 1:
        assert(drains == 2 && timer_starts == 1 && timer_stops == 0);
        now = 1000;
        next_delay = 4000;
        FM_CardioWorker_wake();
        break;
    case 2:
        /* An existing earlier deadline is not canceled on every callback. */
        assert(timer_starts == 1 && timer_stops == 0);
        next_delay = 1000;
        FM_CardioWorker_wake();
        break;
    case 3:
        assert(timer_starts == 2 && timer_stops == 1);
        now = 2000;
        next_delay = 3000;
        timer_start_error = -28;
        fire_deadline(); /* No client poll is needed to revisit a missing callback. */
        break;
    case 4:
        assert(drains == 5 && FM_cardio_worker_timer_error == -28);
        assert(!FM_CardioWorker_ready() && !FM_CardioWorker_enter());
        assert(!FM_cardio_worker_error && FM_cardio_worker_deadline_arms == 2);
        /* A timer failure must not block a late native completion's wake. */
        timer_start_error = 0;
        now = 3000;
        next_delay = 2000;
        FM_CardioWorker_wake();
        break;
    case 5:
        assert(drains == 6 && FM_CardioWorker_ready());
        assert(timer_starts == 4 && FM_cardio_worker_deadline_arms == 3);
        idle = 1;
        next_delay = 0;
        timer_stop_error = -16;
        FM_CardioWorker_wake();
        break;
    case 6:
        assert(drains == 7 && FM_cardio_worker_timer_error == -16);
        assert(!FM_CardioWorker_ready() && deadline_timer->running);
        /* A failed native cancel retains its handle; a later wake retries. */
        timer_stop_error = 0;
        now = 5000;
        fire_deadline();
        break;
    case 7:
        assert(drains == 8 && FM_CardioWorker_ready() && !deadline_timer->running);
        assert(FM_cardio_worker_deadline_wakes == 2);
        assert(FM_CardioWorker_enter());
        before = notifications;
        assert(drainer->drain(drainer->context) == 1);
        assert(notifications == before && FM_CardioWorker_closing());
        assert(!FM_CardioWorker_ready() && !FM_CardioWorker_enter());
        /* This producer was accepted before quiescence. It still publishes
         * native work, which must drain before the worker acknowledges. */
        idle = 0;
        next_delay = 5000;
        FM_CardioWorker_leave();
        assert(drainer->drain(drainer->context) == 1);
        break;
    case 8:
        assert(drains == 9 && native_timer_live && FM_CardioWorker_closing());
        /* Native TIMER has consumed the one-shot slot. A successful cancel
         * can now report no live slot even though its callback is pending
         * or already executing on TIMER's other core. */
        native_timer_live = 0;
#ifdef FM_WORKER_TEST_STALE_DEADLINE
        FM_CardioWorker_wake(); /* Callback fetched, not entered yet. */
#else
        assert(!pthread_create(&timer_thread, NULL, hold_deadline, NULL));
        assert(!pthread_mutex_lock(&timer_mutex));
        while (!deadline_held)
            assert(!pthread_cond_wait(&timer_condition, &timer_mutex));
        assert(!pthread_mutex_unlock(&timer_mutex));
#endif
        assert(drainer->drain(drainer->context) == 1);
        idle = 1;
        next_delay = 0;
        timer_start_error = -28; /* Retirement barrier must be retried. */
        wake_during_drain = 1;
        break;
    case 9:
        assert(drains == 10 && !native_timer_live && !deadline_timer->running);
        assert(barrier_starts == 1 && FM_cardio_worker_timer_error == -28);
        assert(drainer->drain(drainer->context) == 1);
        assert(!FM_CardioWorker_enter());
        timer_start_error = 0;
        wake_during_drain = 1;
        break;
    case 10:
        assert(drains == 11 && native_timer_live && deadline_timer->running);
        assert(barrier_starts == 2 && !FM_cardio_worker_timer_error);
        assert(native_timer_callback == barrier_callback && FM_cardio_worker_deadline_arms == 4);
        before = notifications;
        /* The owner is terminal, but the retirement barrier has not run:
         * the drainer must still retain the region and callback code. */
        assert(drainer->drain(drainer->context) == 1);
        assert(!FM_CardioWorker_enter());
        FM_CardioWorker_wake();
        assert(notifications == before && retained_wakes == 1);
#ifdef FM_WORKER_TEST_STALE_DEADLINE
        deadline_callback(); /* Canceled but already fetched before barrier. */
#else
        assert(deadline_held);
        assert(!pthread_mutex_lock(&timer_mutex));
        deadline_release = 1;
        assert(!pthread_cond_broadcast(&timer_condition));
        assert(!pthread_mutex_unlock(&timer_mutex));
        assert(!pthread_join(timer_thread, NULL));
#endif
        assert(notifications == before && drains == 11);
        assert(drainer->drain(drainer->context) == 1);
        /* Serialized TIMER can execute its barrier only after that older
         * callback has returned. The barrier itself must not wake Cardio. */
        native_timer_live = 0;
        barrier_callback();
        assert(drainer->drain(drainer->context) == 0);
        assert(notifications == before && retained_wakes == 1);
        /* The completion's wake predates the terminal acknowledgement and
         * returns from park once. It must not re-enter native storage. */
        break;
    case 11:
        assert(drains == 11 && retained_wakes == 0);
        assert(drainer->drain(drainer->context) == 0);
        stopping = 1;
        current_task = worker;
        return false; /* Native wait failure ends the entry without spinning. */
    default:
        assert(0);
    }
    assert(retained_wakes > 0);
    --retained_wakes;
    current_task = worker;
    return true;
}

int main(void)
{
    subscribers[0].handler();
    assert(!worker && !drainer && !FM_CardioWorker_enter());
    snapshot.valid = FM_CAMERA_STATE_MODE;
    snapshot.values.mode = FM_CAMERA_STATE_REC;
    subscribers[0].handler();
    assert(worker && drainer && entry && FM_CardioWorker_ready());
    current_task = worker;
    entry(entry_context);
    assert(parks == 12 && drains == 11 && FM_cardio_worker_parked);
    assert(FM_cardio_worker_error == -5 && !FM_cardio_worker_timer_error);
    assert(!native_timer_live && drainer->drain(drainer->context) == 0);
    return 0;
}

