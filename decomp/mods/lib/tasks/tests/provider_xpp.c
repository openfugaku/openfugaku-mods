#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "x70mod.h"
#include "target/fm_tasks_provider.h"

struct native_config {
    void (*entry)(void *);
    unsigned int priority, stack_bytes;
    void *stack, *argument;
    const char *name;
};

static unsigned char stack[1024] __attribute__((aligned(8)));
static int holds, releases, creates, activates, destroys, waits, wakes, delays;
static int create_status, affinity_status, activate_status, destroy_status;
static int order, close_during_notify;
static int stop_during_wait;
static unsigned int expected_mask = 1;
static unsigned int current_task;
bool FM_TasksHostTest_interrupt;

static void entry(void *argument) { (void)argument; }

static int hold(int (*stop)(void *context), void *context)
{
    assert(stop && context);
    ++holds;
    return 7;
}

static void release(int handle)
{
    assert(handle == 7);
    ++releases;
}

static const struct FM_TasksHolder holder = {hold, release};

int dispatch_auto_task_create(unsigned int id, int start, const struct native_config *config)
{
    assert(id == 0 && start == 0 && order++ == 0);
    assert(config->entry == entry && config->priority == 10 && config->stack == stack &&
           config->stack_bytes == sizeof stack && config->argument == (void *)0x1234 &&
           !strcmp(config->name, "TEST"));
    ++creates;
    return create_status;
}

int dispatch_task_allowed_cores(unsigned int id, unsigned int mask)
{
    assert(id == 250 && mask == expected_mask && order++ == 1);
    return affinity_status;
}

int dispatch_auto_task_activate(unsigned int id)
{
    assert(id == 250 && order++ == 2);
    ++activates;
    return activate_status;
}

int dispatch_auto_task_destroy(unsigned int id)
{
    assert(id == 250);
    ++destroys;
    return destroy_status;
}

int dispatch_auto_task_wait(int timeout)
{
    assert(timeout == -1 || timeout == 1000);
    ++waits;
    if (stop_during_wait)
        stop_during_wait = FM_Tasks_providerStop(1) ? 0 : -1;
    return 0;
}

int dispatch_auto_task_notify(unsigned int id)
{
    assert(id == 250);
    ++wakes;
    return 0;
}

int dispatch_delay_request(int milliseconds)
{
    assert(milliseconds == 25);
    ++delays;
    return 0;
}

unsigned int dispatch_current_task(void)
{
    return current_task;
}

static struct FM_TaskConfig config = {
    .channel = 0,
    .priority = 10,
    .stack_bytes = sizeof stack,
    .entry = entry,
    .context = (void *)0x1234,
    .stack = stack,
    .name = "TEST",
    .cores = 1,
};

static void reset(void)
{
    holds = releases = creates = activates = destroys = waits = wakes = delays = order = 0;
    create_status = 250;
    affinity_status = activate_status = destroy_status = 0;
    close_during_notify = 0;
    stop_during_wait = 0;
    expected_mask = 1;
    current_task = 0;
}

int main(void)
{
    FM_TaskId task = 0;
    struct FM_TaskRunning running;

    reset();
    assert(!FM_Tasks_providerStart(&config));
    assert(!FM_Tasks_providerWake(0) && wakes == 0);

    FM_Tasks_providerSetHolder(&holder);
    assert(FM_Tasks_providerStart(&config) == 1);
    assert(holds == 1 && creates == 1 && activates == 1);
    assert(FM_Tasks_providerWake(1) && wakes == 1);
    assert(FM_Tasks_providerPark(1, 25) && delays == 1);
    /* The active task must not become deletable during a device wait. */
    assert(FM_Tasks_waitWake(UINT32_MAX) < 0 && !waits);
    stop_during_wait = 1;
    assert(!FM_Tasks_waitWake(1000) && stop_during_wait == -1 && !destroys);
    stop_during_wait = 1;
    assert(FM_Tasks_providerPark(1, 0) && waits == 2);
    assert(stop_during_wait == 0);
    assert(destroys == 1 && releases == 1);
    assert(!FM_Tasks_providerWake(1) && wakes == 1);

    reset();
    assert(FM_Tasks_providerStart(&config) == 1);
    current_task = 250;
    assert(FM_Tasks_providerCurrent(&running) && running.core == 0 && running.task == 1 &&
           running.native == 250);
    /* A stock task is no task of ours and keeps its kernel number. */
    current_task = 251;
    assert(FM_Tasks_providerCurrent(&running) && running.task == 0 && running.native == 251);
    /* A handler that interrupted our task: the task answer is as it was. */
    current_task = 250;
    FM_TasksHostTest_interrupt = true;
    assert(FM_Tasks_providerCurrent(&running) && running.task == 1 &&
           running.native == FM_TASK_INTERRUPT);
    FM_TasksHostTest_interrupt = false;
    stop_during_wait = 1;
    assert(FM_Tasks_providerPark(1, 0));
    assert(stop_during_wait == 0);

    reset();
    assert(FM_Tasks_providerStart(&config) == 1);
    destroy_status = -5;
    stop_during_wait = 1;
    assert(FM_Tasks_providerPark(1, 0));
    assert(stop_during_wait == -1 && destroys == 1 && releases == 0);
    destroy_status = 0;
    stop_during_wait = 1;
    assert(FM_Tasks_providerPark(1, 0));
    assert(stop_during_wait == 0 && releases == 1);
    (void)task;

    reset();
    create_status = -34;
    assert(!FM_Tasks_providerStart(&config) && releases == 1 && activates == 0);

    reset();
    affinity_status = -22;
    assert(!FM_Tasks_providerStart(&config) && destroys == 1 && releases == 1 && activates == 0);

    reset();
    activate_status = -5;
    assert(!FM_Tasks_providerStart(&config) && destroys == 1 && releases == 1 && activates == 1);

    reset();
    config.cores = 0;
    assert(!FM_Tasks_providerStart(&config) && holds == 0 && creates == 0);
    config.cores = 0x10;
    assert(!FM_Tasks_providerStart(&config) && holds == 0 && creates == 0);
    config.cores = 0xe;
    expected_mask = 0xe;
    assert(FM_Tasks_providerStart(&config) == 1 && holds == 1 && creates == 1);
    stop_during_wait = 1;
    assert(FM_Tasks_providerPark(1, 0));
    reset();
    config.cores = 0xf;
    expected_mask = 0xf;
    assert(FM_Tasks_providerStart(&config) == 1 && holds == 1 && creates == 1);
    stop_during_wait = 1;
    assert(FM_Tasks_providerPark(1, 0));
    return 0;
}
