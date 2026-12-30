/* The one mod task for blocking network work.  lib/lifetime owns the stock
 * task and deletes it while it sleeps between jobs. */
#include "fm_net_worker.h"
#include "fm_stack_budget.h"
#include "fm_power_hold.h"
#include "x70_lifetime.h"

#include <stddef.h>

#if defined(XPP_TARGET) || defined(XP4_TARGET)
#include "fm_tasks.h"
#ifdef XP4_TARGET
#include "gen/net_worker_target.generated.h"
#endif
#else
#include "platform/boot/loadtest.h"
#include "gen/net_worker_target.generated.h"

/* A channel stock never creates on this body (tools/bringup/mod_target.py). */
#define FM_NET_WORKER_CHANNEL NET_WORKER_NET_WORKER_CHANNEL

const unsigned short fm_net_worker_nuttx_task_channels[2] = {
    NET_WORKER_NUTTX_TASK_CHANNEL_FIRST, NET_WORKER_NUTTX_TASK_CHANNEL_SECOND,
};
#endif
#define FM_NET_WORKER_PRIORITY 6

enum {
    WORKER_IDLE = 0,
    WORKER_PENDING = 1,
    WORKER_RUNNING = 2
};

#if defined(XPP_TARGET) || defined(XP4_TARGET)
static FM_TaskId worker_task;
static unsigned char worker_stack[FM_NET_WORKER_STACK] __attribute__((aligned(8)));
#else
static struct x70_task worker_task;
#endif
static volatile unsigned int worker_state;
static volatile unsigned int worker_lock;
static fm_net_worker_job worker_job;
static void *worker_context;
static volatile int worker_result;
static int worker_started;

FM_STACK_TASK(worker_entry, FM_NET_WORKER_STACK);
#if defined(XPP_TARGET) || defined(XP4_TARGET)
static void worker_entry(void *argument)
#else
static void worker_entry(void)
#endif
{
#if defined(XPP_TARGET) || defined(XP4_TARGET)
    (void)argument;
#endif
    for (;;) {
        while (fm_net_worker_poll()) {
        }
#if defined(XPP_TARGET) || defined(XP4_TARGET)
        (void)FM_Tasks_park(worker_task, 0);
#else
        x70_task_wait(&worker_task);
#endif
    }
}

int fm_net_worker_start(void)
{
    int result;
#if defined(XPP_TARGET) || defined(XP4_TARGET)
    const struct FM_TaskConfig configuration = {
#ifdef XP4_TARGET
        .channel = NET_WORKER_NET_WORKER_CHANNEL,
#else
        .channel = 0,
#endif
        .priority = FM_NET_WORKER_PRIORITY,
        .stack_bytes = sizeof worker_stack, .entry = worker_entry, .context = 0,
        .stack = worker_stack, .name = "FM_NET", .cores = 1
    };
#else
    struct loadtest_task_configuration configuration;
#endif

    if (worker_started) {
        return 0;
    }

#if defined(XPP_TARGET) || defined(XP4_TARGET)
    result = FM_Tasks_start(&configuration, &worker_task) ? 0 : -5;
#else
    configuration.channel = FM_NET_WORKER_CHANNEL;
    configuration.name = "net";
    configuration.priority = FM_NET_WORKER_PRIORITY;
    configuration.stack_size = FM_NET_WORKER_STACK;
    configuration.entry = worker_entry;
    configuration.argument = 0;
    configuration.reserved18 = 0;

    result = x70_task_create(&worker_task, &configuration);
#endif
    if (result != 0) {
        return result;
    }
    worker_started = 1;
    return 0;
}

#if defined(XPP_TARGET) || defined(XP4_TARGET)
int fm_net_worker_stop(void)
{
    if (fm_net_worker_busy() || !FM_Tasks_stop(worker_task))
        return 1;
    worker_started = 0;
    return 0;
}
#endif

static int passive_job;

static int submit(fm_net_worker_job job, void *context, int passive)
{
    if (job == NULL || !worker_started) {
        return -1;
    }

    while (__sync_lock_test_and_set(&worker_lock, 1)) {
    }
    if (worker_state != WORKER_IDLE) {
        __sync_lock_release(&worker_lock);
        return -2;
    }
    passive_job = passive;
    worker_job = job;
    worker_context = context;
    __sync_synchronize();
    worker_state = WORKER_PENDING;
    __sync_lock_release(&worker_lock);
#if defined(XPP_TARGET) || defined(XP4_TARGET)
    (void)FM_Tasks_wake(worker_task);
#else
    x70_task_signal(&worker_task);
#endif
    return 0;
}

int fm_net_worker_submit(fm_net_worker_job job, void *context)
{
    return submit(job, context, 0);
}

int FM_NetWorker_submitPassive(fm_net_worker_job job, void *context)
{
    return submit(job, context, 1);
}

int fm_net_worker_poll(void)
{
    fm_net_worker_job job;
    void *context;
    int held;

    if (!__sync_bool_compare_and_swap(&worker_state, WORKER_PENDING,
                                      WORKER_RUNNING)) {
        return 0;
    }

    job = worker_job;
    context = worker_context;
    worker_job = NULL;
    /* A network job (Wi-Fi, an update check or download, a photo sync) is
     * activity: auto power-off waits until it ends. */
    held = !passive_job && FM_PowerHold_take() == 0;
    if (job != NULL) {
        worker_result = job(context);
    } else {
        worker_result = 0;
    }
    if (held) {
        FM_PowerHold_give();
    }
    __sync_synchronize();
    worker_state = WORKER_IDLE;
    return 1;
}

int fm_net_worker_busy(void)
{
    return worker_state != WORKER_IDLE;
}

int fm_net_worker_last_result(void)
{
    return worker_result;
}
