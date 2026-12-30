#include "../../include/target/fm_tasks_provider.h"

bool FM_TasksExr2Priority_present(void) { return false; }

bool FM_Tasks_providerDefer(struct FM_TaskStanding *standing)
{
    (void)standing;
    return false;
}

void FM_Tasks_providerEndDefer(const struct FM_TaskStanding *standing) { (void)standing; }
