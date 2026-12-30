/* Stock tasks that TEARDOWN deletes (x70_lifetime.h). A task is deleted only
 * while parked at one of its safe points, so it never stops inside a unit of
 * work. Fixed channels use dispatch_terminate_task, the stock delete of a
 * channel task, which also releases its kernel stack. */
#include "x70mod.h"
#include "api.h"
#include "x70_lifetime.h"

extern int kernel_sleep_task(void);

static int stop(void *context)
{
    struct x70_task *task = context;
    if (task->id <= 0) return 0;
    if (!task->parked) return X70_LIFETIME_BUSY;
    task->destroy((unsigned int)task->id);
    task->id = 0;
    return 0;
}

int x70_task_hold(struct x70_task *task, void (*destroy)(unsigned int id))
{
    int handle = x70_lifetime_hold(stop, task);
    task->hold = handle;
    task->parked = 0;
    task->destroy = destroy;
    task->id = 0;
    return handle;
}

int x70_task_stop(struct x70_task *task)
{
    int result = stop(task);
    if (result == 0 && task->hold > 0) {
        x70_lifetime_release(task->hold);
        task->hold = 0;
    }
    return result;
}

void x70_task_abandon(struct x70_task *task)
{
    task->id = 0;
    x70_lifetime_release(task->hold);
}

static void terminate(unsigned int id)
{
    dispatch_terminate_task(id);
}

int x70_task_create(struct x70_task *task, const struct loadtest_task_configuration *configuration)
{
    int result = x70_task_hold(task, terminate);
    if (result < 0) return result;
    task->id = configuration->channel;
    result = dispatch_create_task(configuration);
    if (result != 0) x70_task_abandon(task);
    return result;
}

void x70_task_sleep(struct x70_task *task, unsigned int ticks)
{
    task->parked = 1;
    dispatch_delay_ticks(ticks);
    task->parked = 0;
}

void x70_task_wait(struct x70_task *task)
{
    task->parked = 1;
    kernel_sleep_task();
    task->parked = 0;
}

extern int dispatch_signal_task_or_current(unsigned int task);

void x70_task_signal(struct x70_task *task)
{
    int id = task->id;
    if (id > 0) (void)dispatch_signal_task_or_current((unsigned int)id);
}
