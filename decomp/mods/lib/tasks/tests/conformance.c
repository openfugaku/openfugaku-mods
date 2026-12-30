#include <assert.h>
#include <stdint.h>

#include "target/fm_tasks_provider.h"

static struct FM_TasksCapabilities capabilities = {1, 1, 1, 1, 1, 1, 1, 1, 1};
static FM_TaskId next_task = 1;
static FM_TimerId next_timer = 1;
static int starts, parks, wakes, stops, ui, cancels, stacks, currents;
static uint32_t priority = 6;
static int refuse_defer;
static int refuse_start, refuse_after;
static FM_TasksTimerCallback timer_callback;
static void *timer_context;
static int timer_repeat;
static int holds, releases;

static int fake_stop(void *context)
{
    (void)context;
    return 0;
}

static int fake_hold(int (*stop)(void *context), void *context)
{
    (void)stop;
    (void)context;
    ++holds;
    return 41;
}

static void fake_release(int handle)
{
    assert(handle == 41);
    ++releases;
}

struct FM_TasksCapabilities FM_Tasks_providerCapabilities(void)
{
    return capabilities;
}

FM_TaskId FM_Tasks_providerStart(const struct FM_TaskConfig *config)
{
    (void)config;
    if (refuse_start) return 0;
    ++starts;
    return next_task++;
}

static FM_TaskId parked, running_task = 7;

bool FM_Tasks_providerPark(FM_TaskId task, uint32_t milliseconds)
{
    parked = task;
    (void)milliseconds;
    ++parks;
    return true;
}

bool FM_Tasks_providerWake(FM_TaskId task)
{
    (void)task;
    ++wakes;
    return true;
}

bool FM_Tasks_providerStop(FM_TaskId task)
{
    (void)task;
    ++stops;
    return true;
}

bool FM_Tasks_providerOnUi(FM_TaskFunction function, void *context)
{
    (void)function;
    (void)context;
    ++ui;
    return true;
}

FM_TimerId FM_Tasks_providerAfter(uint32_t milliseconds, FM_TasksTimerCallback callback,
                                  void *context, bool repeat)
{
    (void)milliseconds;
    if (refuse_after) return 0;
    timer_callback = callback;
    timer_context = context;
    timer_repeat = repeat;
    return next_timer++;
}

bool FM_Tasks_providerCancel(FM_TimerId timer)
{
    (void)timer;
    ++cancels;
    return true;
}

bool FM_Tasks_providerOnStack(const struct FM_TaskStack *stack, FM_TaskFunction function,
                              void *context)
{
    (void)stack;
    (void)function;
    (void)context;
    ++stacks;
    return true;
}

static uint32_t provider_core;
uint32_t FM_Tasks_providerCore(void) { return provider_core; }

bool FM_Tasks_providerCurrent(struct FM_TaskRunning *out)
{
    out->core = 1;
    out->task = running_task;
    out->native = 41;
    ++currents;
    return true;
}

bool FM_Tasks_providerDefer(struct FM_TaskStanding *standing)
{
    if (refuse_defer) return false;
    standing->priority = priority++;
    return true;
}

void FM_Tasks_providerEndDefer(const struct FM_TaskStanding *standing)
{
    priority = standing->priority;
}

unsigned int FM_Tasks_providerEnter(void) { return 0; }
void FM_Tasks_providerLeave(unsigned int token) { (void)token; }
void FM_Tasks_providerSetHolder(const struct FM_TasksHolder *holder) { (void)holder; }

static void called(void *context)
{
    int *count = context;
    ++*count;
}

int main(void)
{
    struct FM_TasksCapabilities caps;
    int fired = 0;
    unsigned char stack[1024] __attribute__((aligned(8)));
    struct FM_TaskConfig config = {
        .channel = 0,
        .priority = 10,
        .stack_bytes = sizeof stack,
        .entry = called,
        .context = &fired,
        .stack = stack,
        .name = "test",
        .cores = 1,
    };
    struct FM_TaskRunning running;
    struct FM_TaskStack on_stack = {0, 0};
    FM_TaskId task = 0;
    FM_TimerId timer;

    assert(FM_Tasks_capabilities(&caps));
    assert(caps.start && caps.park && caps.wake && caps.stop);
    assert(caps.onUi && caps.timers && caps.stack && caps.current && caps.defer);
    assert(!FM_Tasks_capabilities(0));

    assert(FM_Tasks_start(&config, &task));
    assert(task == 1 && starts == 1);
    assert(!FM_Tasks_start(0, &task));
    assert(!FM_Tasks_start(&config, 0));
    config.entry = 0;
    assert(!FM_Tasks_start(&config, &task));
    config.entry = called;
    config.stack_bytes = 128;
    assert(!FM_Tasks_start(&config, &task));
    config.stack_bytes = 1027;
    assert(!FM_Tasks_start(&config, &task));
    config.stack_bytes = sizeof stack;
    config.stack = 0;
    assert(!FM_Tasks_start(&config, &task));
    config.stack = stack;
    config.cores = 0;
    assert(!FM_Tasks_start(&config, &task));
    config.cores = 1;
    refuse_start = 1;
    assert(!FM_Tasks_start(&config, &task));
    refuse_start = 0;

    assert(FM_Tasks_park(task, 25) && parks == 1);
    assert(FM_Tasks_wake(task) && wakes == 1);
    assert(FM_Tasks_stop(task) && stops == 1);
    /* A new task that runs before its id is stored parks as itself. */
    assert(FM_Tasks_park(0, 25) && parked == 7 && parks == 2);
    running_task = 0;
    assert(!FM_Tasks_park(0, 25) && parks == 2);
    running_task = 7;
    assert(!FM_Tasks_wake(0));
    assert(!FM_Tasks_stop(0));

    assert(FM_Tasks_onUi(called, &fired));
    assert(!FM_Tasks_onUi(0, &fired));
    assert(ui == 1);

    timer = FM_Tasks_after(10, called, &fired, 0);
    assert(timer == 1);
    timer_callback(timer_context);
    assert(fired == 1);
    assert(FM_Tasks_cancel(timer) && cancels == 1);
    assert(!FM_Tasks_cancel(0));
    assert(!FM_Tasks_after(10, 0, 0, 0));
    refuse_after = 1;
    assert(!FM_Tasks_after(10, called, &fired, 0));
    refuse_after = 0;

    assert(!FM_Tasks_onStack(0, called, 0));
    assert(!FM_Tasks_onStack(&on_stack, called, 0));
    on_stack.base = stack;
    on_stack.bytes = 128;
    assert(!FM_Tasks_onStack(&on_stack, called, 0));
    on_stack.bytes = 512;
    assert(FM_Tasks_onStack(&on_stack, called, 0) && stacks == 1);
    assert(!FM_Tasks_onStack(&on_stack, 0, 0));

    assert(FM_Tasks_current(&running));
    assert(running.core == 1 && running.task == 7 && running.native == 41 && currents == 3);
    assert(!FM_Tasks_current(0));

    {
        struct FM_TaskStanding standing = {0};
        assert(FM_Tasks_defer(&standing));
        assert(standing.priority == 6 && priority == 7);
        FM_Tasks_endDefer(&standing);
        assert(priority == 6);
        assert(!FM_Tasks_defer(0));
        FM_Tasks_endDefer(0);
        assert(priority == 6);
        refuse_defer = 1;
        standing.priority = 0;
        assert(!FM_Tasks_defer(&standing));
        assert(standing.priority == 0 && priority == 6);
        refuse_defer = 0;
    }

    assert(FM_Tasks_acquire(fake_stop, 0) == 0);
    FM_Tasks_release(41);
    assert(releases == 0);
    {
        static const struct FM_TasksHolder holder = {fake_hold, fake_release};
        FM_Tasks_setHolder(&holder);
        assert(FM_Tasks_acquire(fake_stop, 0) == 41 && holds == 1);
        FM_Tasks_release(41);
        assert(releases == 1);
        FM_Tasks_release(0);
        assert(releases == 1);
        FM_Tasks_setHolder(0);
        assert(FM_Tasks_acquire(fake_stop, 0) == 0);
    }

    (void)timer_repeat;
    provider_core = 0;
    assert(FM_Tasks_core() == 0);
    provider_core = 1;
    assert(FM_Tasks_core() == 1);
    return 0;
}
