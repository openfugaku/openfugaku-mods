#include "../../include/target/fm_tasks_provider.h"

/* Kernel 0's, priorities 1 (highest) to 16, task 0 the caller: core 0's
 * tasks only. A task row (0x38 bytes) keeps its priority less one at +0xd. */
extern int kernel_change_task_priority(int task, unsigned int priority);
extern volatile unsigned int kernel0_running_task, kernel0_interrupt_nesting;
extern unsigned char kernel0_task_table[];

#define TASK_ROW 0x38u
#define TASK_ROWS 120u
#define LOWEST 16u

bool FM_TasksExr2Priority_present(void) { return true; }

bool FM_Tasks_providerDefer(struct FM_TaskStanding *standing)
{
    unsigned int base = (unsigned int)(unsigned long)kernel0_task_table, running, priority;
    if (FM_Tasks_core() || kernel0_interrupt_nesting) return false;
    running = kernel0_running_task;
    if (running < base || running >= base + TASK_ROWS * TASK_ROW || (running - base) % TASK_ROW)
        return false;
    priority = kernel0_task_table[running - base + 0xdu] + 1u;
    if (priority >= LOWEST || kernel_change_task_priority(0, priority + 1u) != 0) return false;
    standing->priority = priority;
    return true;
}

void FM_Tasks_providerEndDefer(const struct FM_TaskStanding *standing)
{
    (void)kernel_change_task_priority(0, standing->priority);
}
