#include "fm_tasks.h"
#include "target/fm_tasks_provider.h"

static const struct FM_TasksHolder *holder;

void FM_Tasks_setHolder(const struct FM_TasksHolder *value)
{
    unsigned int token = FM_Tasks_providerEnter();
    holder = value;
    FM_Tasks_providerLeave(token);
    FM_Tasks_providerSetHolder(value);
}

int FM_Tasks_acquire(int (*stop)(void *context), void *context)
{
    const struct FM_TasksHolder *current;
    unsigned int token = FM_Tasks_providerEnter();
    current = holder;
    FM_Tasks_providerLeave(token);
    return current && current->hold ? current->hold(stop, context) : 0;
}

void FM_Tasks_release(int handle)
{
    const struct FM_TasksHolder *current;
    unsigned int token;
    if (handle <= 0) return;
    token = FM_Tasks_providerEnter();
    current = holder;
    FM_Tasks_providerLeave(token);
    if (current && current->release) current->release(handle);
}

static bool aligned(uint32_t bytes)
{
    return bytes >= 200u && !(bytes & 7u);
}

bool FM_Tasks_capabilities(struct FM_TasksCapabilities *out)
{
    struct FM_TasksCapabilities value;
    if (!out) return false;
    value = FM_Tasks_providerCapabilities();
    out->start = value.start;
    out->park = value.park;
    out->wake = value.wake;
    out->stop = value.stop;
    out->onUi = value.onUi;
    out->timers = value.timers;
    out->stack = value.stack;
    out->current = value.current;
    out->defer = value.defer;
    return true;
}

bool FM_Tasks_start(const struct FM_TaskConfig *config, FM_TaskId *task)
{
    FM_TaskId started;
    if (!config || !config->entry || !task || !config->stack ||
        ((unsigned long)config->stack & 7u) || !aligned(config->stack_bytes) ||
        !config->cores) return false;
    started = FM_Tasks_providerStart(config);
    if (!started) return false;
    *task = started;
    return true;
}

bool FM_Tasks_park(FM_TaskId task, uint32_t milliseconds)
{
    struct FM_TaskRunning running;
    /* A task started on another core can get here before FM_Tasks_start has
     * stored its id for it. Only the running task parks, so ask for it. */
    if (!task && FM_Tasks_current(&running)) task = running.task;
    return task && FM_Tasks_providerPark(task, milliseconds);
}

bool FM_Tasks_wake(FM_TaskId task)
{
    return task && FM_Tasks_providerWake(task);
}

bool FM_Tasks_stop(FM_TaskId task)
{
    return task && FM_Tasks_providerStop(task);
}

bool FM_Tasks_onUi(FM_TaskFunction function, void *context)
{
    return function && FM_Tasks_providerOnUi(function, context);
}

FM_TimerId FM_Tasks_after(uint32_t milliseconds, FM_TaskFunction function,
                          void *context, bool repeat)
{
    return function ? FM_Tasks_providerAfter(milliseconds, function, context, repeat) : 0;
}

bool FM_Tasks_cancel(FM_TimerId timer)
{
    return timer && FM_Tasks_providerCancel(timer);
}

bool FM_Tasks_onStack(const struct FM_TaskStack *stack, FM_TaskFunction function,
                      void *context)
{
    if (!stack || !stack->base || !function || stack->bytes < 256u) return false;
    return FM_Tasks_providerOnStack(stack, function, context);
}

bool FM_Tasks_current(struct FM_TaskRunning *out)
{
    return out && FM_Tasks_providerCurrent(out);
}

uint32_t FM_Tasks_core(void)
{
    return FM_Tasks_providerCore();
}

bool FM_Tasks_defer(struct FM_TaskStanding *standing)
{
    return standing && FM_Tasks_providerDefer(standing);
}

void FM_Tasks_endDefer(const struct FM_TaskStanding *standing)
{
    if (standing) FM_Tasks_providerEndDefer(standing);
}
