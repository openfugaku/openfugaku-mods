#include "fm_event.h"
#include "fm_tasks.h"
#include "target/fm_tasks_provider.h"
#include "x70_lifetime.h"
#include "x70mod.h"

static int hold(int (*stop)(void *context), void *context)
{
    return x70_lifetime_hold(stop, context);
}

static void release(int handle)
{
    x70_lifetime_release(handle);
}

static const struct FM_TasksHolder holder = {hold, release};

static void registerHolder(void)
{
    FM_Tasks_setHolder(&holder);
}

FM_ON(FM_BootScreenOn, registerHolder);
FM_ON(FM_BootBackground, registerHolder);
