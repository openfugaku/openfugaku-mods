/* The shared timer only publishes work. Native storage calls belong to this task. */
#include "../include/fm_cardio_xpp_state.h"
#include "fm_tasks.h"
#include "fm_camera_state.h"
#include "x70_lifetime.h"
#include "fm_stack_budget.h"

X70_SHARED FM_TaskId FM_worker;
X70_SHARED volatile unsigned int FM_cardio_worker_parked;
X70_SHARED static volatile unsigned int FM_pending;
/* The high bit closes admission. The remaining bits count active producers. */
#define FM_CARDIO_ADMISSION_CLOSED (1u << 31)
X70_SHARED static unsigned int FM_admission;
/* Acknowledged by the owner after every accepted producer and native bank
 * has drained and timer retirement is armed. A retained wake may still
 * return from park; it must never enter Cardio again after this
 * acknowledgement. The lifetime drain separately waits for the barrier. */
X70_SHARED static unsigned int FM_quiesced;
X70_SHARED static struct x70_timer FM_deadline_timer;
X70_SHARED static unsigned int FM_deadline_at, FM_deadline_armed;
X70_SHARED static unsigned int FM_deadline_fired;
X70_SHARED static unsigned int FM_deadline_ever_armed, FM_deadline_retiring;
enum { FM_BARRIER_UNUSED, FM_BARRIER_ARMED, FM_BARRIER_PASSED };
X70_SHARED static unsigned int FM_deadline_barrier;
X70_SHARED static unsigned char FM_stack[8192] __attribute__((aligned(8)));
X70_SHARED volatile unsigned int FM_cardio_worker_starts, FM_cardio_worker_wakes, FM_cardio_worker_runs;
X70_SHARED volatile unsigned int FM_cardio_worker_deadline_arms, FM_cardio_worker_deadline_wakes;
X70_SHARED volatile int FM_cardio_worker_error;
/* A timer failure closes new admission, but callbacks must still wake the
 * owner to drain requests it already accepted. */
X70_SHARED volatile int FM_cardio_worker_timer_error;

/* Starts that failed and wait for the next camera state change; the drain is registered once. */
X70_SHARED volatile unsigned int FM_cardio_worker_start_failures;
X70_SHARED static unsigned char FM_drain_registered;

int FM_CardioWorker_owner(void)
{
    struct FM_TaskRunning running;
    return FM_worker && FM_Tasks_current(&running) && running.task == FM_worker;
}
int FM_CardioWorker_closing(void)
{
    return (__atomic_load_n(&FM_admission, __ATOMIC_ACQUIRE) & FM_CARDIO_ADMISSION_CLOSED) != 0;
}
int FM_CardioWorker_ready(void)
{
    return FM_worker && !FM_CardioWorker_closing() &&
        !FM_cardio_worker_error && !FM_cardio_worker_timer_error;
}
int FM_CardioWorker_enter(void)
{
    unsigned int admission;
    if (!FM_CardioWorker_ready()) return 0;
    admission = __atomic_load_n(&FM_admission, __ATOMIC_RELAXED);
    do {
        if (admission & FM_CARDIO_ADMISSION_CLOSED) return 0;
    } while (!__atomic_compare_exchange_n(&FM_admission, &admission, admission + 1, 0,
                                          __ATOMIC_ACQUIRE, __ATOMIC_RELAXED));
    return 1;
}
void FM_CardioWorker_leave(void)
{
    __atomic_fetch_sub(&FM_admission, 1u, __ATOMIC_RELEASE);
}
void FM_CardioWorker_wake(void)
{
    if (!FM_worker || FM_cardio_worker_error ||
        __atomic_load_n(&FM_quiesced, __ATOMIC_ACQUIRE) ||
        !__sync_bool_compare_and_swap(&FM_pending, 0, 1)) return;
    FM_cardio_worker_wakes++;
    if (!FM_Tasks_wake(FM_worker)) __sync_lock_release(&FM_pending);
}

/* The shared software-timer task performs no storage work or timeout
 * transitions. Its only operation is a coalesced wake of the owner. */
static void FM_deadline_wake(void)
{
    __atomic_store_n(&FM_deadline_fired, 1u, __ATOMIC_RELEASE);
    FM_cardio_worker_deadline_wakes++;
    FM_CardioWorker_wake();
}

static int FM_deadline_stop(void)
{
    int status;
    if (FM_deadline_timer.running) {
        status = x70_timer_stop(&FM_deadline_timer);
        if (status) {
            /* The lifetime timer clears running before native cancel. A
             * failed cancel still owns its handle and must be tried again. */
            FM_deadline_timer.running = 1;
            FM_cardio_worker_timer_error = status;
            return 0;
        }
    }
    FM_deadline_armed = 0;
    return 1;
}

/* Only the worker starts or stops its deadline timer. An earlier timer is
 * retained when a callback moves the next deadline later, avoiding a native
 * cancel/start pair for every chunk. The extra early wake recomputes the
 * current deadline. Times are within the core's bounded watchdog horizon. */
static int FM_deadline_update(unsigned int milliseconds)
{
    unsigned int now, remaining;
    int status;
    /* Accepted native banks may still need deadlines while admission is
     * closed. Retirement starts only after those banks and producers drain;
     * from that point no deadline can overtake the retirement barrier. */
    if (__atomic_load_n(&FM_deadline_retiring, __ATOMIC_ACQUIRE)) return 0;
    if (__atomic_exchange_n(&FM_deadline_fired, 0u, __ATOMIC_ACQ_REL))
        FM_deadline_armed = 0;
    if (!milliseconds) {
        if (!FM_deadline_stop()) return 0;
        FM_cardio_worker_timer_error = 0;
        return 1;
    }
    now = (unsigned int)dispatch_elapsed_milliseconds(0);
    remaining = FM_deadline_at - now;
    if (FM_deadline_armed && (int)remaining > 0 && milliseconds >= remaining)
        return 1;
    if (!FM_deadline_stop()) return 0;
    status = x70_timer_start(&FM_deadline_timer, X70_TIMER_ONESHOT,
                             milliseconds, FM_deadline_wake);
    if (status) {
        FM_cardio_worker_timer_error = status;
        return 0;
    }
    FM_deadline_at = now + milliseconds;
    FM_deadline_armed = 1;
    FM_deadline_ever_armed = 1;
    FM_cardio_worker_timer_error = 0;
    FM_cardio_worker_deadline_arms++;
    return 1;
}

static void FM_deadline_retired(void)
{
    /* Like lib/work's barrier_tick, this runs on the same serialized stock
     * TIMER task after every previously fetched deadline callback. Cancel
     * alone cannot prove that a callback on the other core has returned.
     * This is the final shared-state access: no wake or timer operation may
     * follow it. The lifetime protocol accepts the return-instruction window
     * after this publication, as it does for the shared work scheduler. */
    __atomic_store_n(&FM_deadline_barrier, FM_BARRIER_PASSED, __ATOMIC_RELEASE);
}

/* The worker owns retirement until it acknowledges terminal quiescence. If
 * its native wait failed, the lifetime drainer is the only remaining owner.
 * A failed cancel/start retains the region and is retried by the next drain. */
static int FM_deadline_retire(void)
{
    int status;
    __atomic_store_n(&FM_deadline_retiring, 1u, __ATOMIC_RELEASE);
    if (!FM_deadline_ever_armed) {
        FM_cardio_worker_timer_error = 0;
        __atomic_store_n(&FM_deadline_barrier, FM_BARRIER_PASSED, __ATOMIC_RELEASE);
        return 1;
    }
    if (__atomic_load_n(&FM_deadline_barrier, __ATOMIC_ACQUIRE) != FM_BARRIER_UNUSED) return 1;
    if (!FM_deadline_stop()) return 0;
    /* Publish ARMED before native start: a fast callback may pass the
     * barrier before start returns. Reuse the now-canceled timer record. */
    __atomic_store_n(&FM_deadline_barrier, FM_BARRIER_ARMED, __ATOMIC_RELEASE);
    status = x70_timer_start(&FM_deadline_timer, X70_TIMER_ONESHOT, 1, FM_deadline_retired);
    if (status) {
        __atomic_store_n(&FM_deadline_barrier, FM_BARRIER_UNUSED, __ATOMIC_RELEASE);
        FM_cardio_worker_timer_error = status;
        return 0;
    }
    FM_cardio_worker_timer_error = 0;
    return 1;
}

static int FM_deadline_retired_ready(void)
{
    return __atomic_load_n(&FM_deadline_barrier, __ATOMIC_ACQUIRE) == FM_BARRIER_PASSED;
}

FM_STACK_TASK(FM_worker_entry, 8192);
static void FM_worker_entry(void *argument)
{
    (void)argument;
    for (;;) {
        FM_cardio_worker_parked = 0;
        __sync_lock_release(&FM_pending);
        if (!__atomic_load_n(&FM_quiesced, __ATOMIC_ACQUIRE) && !x70_lifetime_stopping()) {
            FM_cardio_worker_runs++;
            FM_CardioWorker_drain();
            if (__atomic_load_n(&FM_admission, __ATOMIC_ACQUIRE) == FM_CARDIO_ADMISSION_CLOSED &&
                FM_CardioWorker_idle()) {
                if (FM_deadline_retire())
                    __atomic_store_n(&FM_quiesced, 1u, __ATOMIC_RELEASE);
            } else {
                (void)FM_deadline_update(FM_CardioWorker_next_wake_ms());
            }
        }
        /* The task provider owns the native park/destroy proof. This flag
         * describes every safe point, including a successful ordinary wait;
         * publish it after the drain's own stores (another core reads it). */
        __atomic_store_n(&FM_cardio_worker_parked, 1u, __ATOMIC_RELEASE);
        if (!FM_Tasks_park(FM_worker, 0)) {
            __atomic_store_n(&FM_cardio_worker_error, -5, __ATOMIC_RELEASE);
            /* Returning hands control to the native task trampoline. Keep the
             * lifetime hold until native destroy confirms storage is unused. */
            return;
        }
    }
}
static int FM_worker_quiesce(void *unused)
{
    unsigned int previous;
    (void)unused;
    previous = __atomic_fetch_or(&FM_admission, FM_CARDIO_ADMISSION_CLOSED, __ATOMIC_ACQ_REL);
    if (previous & ~FM_CARDIO_ADMISSION_CLOSED) return 1;
    if (!FM_worker) return 0;
    if (__atomic_load_n(&FM_quiesced, __ATOMIC_ACQUIRE)) return !FM_deadline_retired_ready();
    if (__atomic_load_n(&FM_cardio_worker_error, __ATOMIC_ACQUIRE)) {
        /* Native wait failed and the entry returned. No owner can mutate
         * this timer now; retain the region unless its work and timer drain. */
        if (!FM_CardioWorker_idle() || !FM_deadline_retire()) return 1;
        __atomic_store_n(&FM_quiesced, 1u, __ATOMIC_RELEASE);
        return !FM_deadline_retired_ready();
    }
    FM_CardioWorker_wake();
    return 1;
}
static struct x70_lifetime_drain FM_drain = {0, FM_worker_quiesce, 0};
static void FM_worker_mode(void)
{
    int mode = FM_CameraState_mode();
    const struct FM_TaskConfig configuration = {
        .channel = 0, .priority = 10, .stack_bytes = sizeof FM_stack,
        .entry = FM_worker_entry, .context = 0, .stack = FM_stack,
        .name = "FM_CARDIO", .cores = 1
    };
    if (!FM_CameraState_normalMode(mode) || FM_worker || FM_cardio_worker_error ||
        FM_CardioWorker_closing() || x70_lifetime_stopping()) return;
    if (!FM_drain_registered) {
        if (x70_lifetime_drain_register(&FM_drain)) {
            FM_cardio_worker_error = -22;
            return;
        }
        FM_drain_registered = 1;
    }
    /* A start can fail before the task provider or the native task pool is
     * ready (seen on the camera, never in the emulator). It is not final: the
     * next camera state change, such as entering PLAY, tries again. */
    if (!FM_Tasks_start(&configuration, &FM_worker)) {
        FM_worker = 0;
        FM_cardio_worker_start_failures++;
        return;
    }
    FM_cardio_worker_starts++;
}
FM_ON(FM_CameraStateChanged, FM_worker_mode);

