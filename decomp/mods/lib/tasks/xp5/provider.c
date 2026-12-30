#include "../include/target/fm_tasks_provider.h"

static const struct FM_TasksHolder *holder;

void FM_Tasks_providerSetHolder(const struct FM_TasksHolder *value) { holder = value; }
int FM_Tasks_providerAcquire(int (*stop)(void *context), void *context)
{
    (void)stop;
    (void)context;
    return holder && holder->hold ? holder->hold(stop, context) : 0;
}
void FM_Tasks_providerRelease(int handle)
{
    if (handle > 0 && holder && holder->release) holder->release(handle);
}

struct FM_TasksCapabilities FM_Tasks_providerCapabilities(void)
{
    struct FM_TasksCapabilities capabilities = {0};
    capabilities.current = 1;
    return capabilities;
}
FM_TaskId FM_Tasks_providerStart(const struct FM_TaskConfig *config)
{
    (void)config;
    return 0;
}
bool FM_Tasks_providerPark(FM_TaskId task, uint32_t milliseconds)
{
    (void)task;
    (void)milliseconds;
    return false;
}
bool FM_Tasks_providerWake(FM_TaskId task) { (void)task; return false; }
bool FM_Tasks_providerStop(FM_TaskId task) { (void)task; return false; }
bool FM_Tasks_providerOnUi(FM_TaskFunction function, void *context)
{
    (void)function;
    (void)context;
    return false;
}
FM_TimerId FM_Tasks_providerAfter(uint32_t milliseconds,
                                  FM_TasksTimerCallback callback, void *context,
                                  bool repeat)
{
    (void)milliseconds;
    (void)callback;
    (void)context;
    (void)repeat;
    return 0;
}
bool FM_Tasks_providerCancel(FM_TimerId timer) { (void)timer; return false; }
bool FM_Tasks_providerOnStack(const struct FM_TaskStack *stack, FM_TaskFunction function,
                              void *context)
{
    (void)stack;
    (void)function;
    (void)context;
    return false;
}

/* X-Processor 5 has four A53 cores; the MPIDR affinity level 0 names the
 * running core. No scheduler task index is located. */
uint32_t FM_Tasks_providerCore(void)
{
    unsigned long mpidr;
    __asm__ volatile("mrs %0, mpidr_el1" : "=r"(mpidr));
    return (uint32_t)(mpidr & 0xffu);
}

bool FM_Tasks_providerCurrent(struct FM_TaskRunning *out)
{
    if (!out) return false;
    out->core = FM_Tasks_providerCore();
    out->task = 0;
    out->native = 0;
    return true;
}

unsigned int FM_Tasks_providerEnter(void)
{
    unsigned long state;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #3" : "=r"(state) :: "memory");
    return (unsigned int)state;
}
void FM_Tasks_providerLeave(unsigned int state)
{
    __asm__ volatile("msr daif, %0" :: "r"((unsigned long)state) : "memory");
}

bool FM_Tasks_providerDefer(struct FM_TaskStanding *standing)
{
    (void)standing;
    return false;
}

void FM_Tasks_providerEndDefer(const struct FM_TaskStanding *standing)
{
    (void)standing;
}
