/* The event and timer paths only signal the user-started worker. */
#ifdef __arm__
#pragma GCC target("general-regs-only")
#endif

#include "notify.h"
#include "fm_cardio_events.h"
#include "fm_stack_budget.h"
#include "x70mod.h"

extern volatile unsigned char ui_mode;

X70_SHARED FM_TaskId FM_lutConvertWorker;
X70_SHARED unsigned int FM_lutConvertCanceled;
X70_SHARED volatile struct FM_LutConvertProbe FM_LutConvertProbe;

int FM_LutConvert_recordMode(void)
{
    unsigned int mode = ui_mode;
    return mode == 3 || mode == 5;
}

int FM_LutConvert_active(void)
{
    return __atomic_load_n(&FM_LutConvertProbe.state, __ATOMIC_ACQUIRE) == FM_LUT_CONVERSION_RUNNING;
}

int FM_LutConvert_cancelled(void)
{
    return __atomic_load_n(&FM_lutConvertCanceled, __ATOMIC_ACQUIRE) ||
        !FM_LutConvert_recordMode() || x70_lifetime_stopping();
}

int FM_LutConvert_canWrite(struct FM_CardioJob *job)
{
    /* Cardio calls again on the media task immediately before executing the
     * open. It samples no hardware from this hook. */
    (void)job;
    return !FM_LutConvert_cancelled();
}

void FM_LutConvert_wake(void)
{
    if (FM_LutConvert_active())
        (void)FM_Tasks_wake(FM_lutConvertWorker);
}

void FM_LutConvert_cancel(void)
{
    if (FM_LutConvert_active()) {
        __atomic_store_n(&FM_lutConvertCanceled, 1, __ATOMIC_RELEASE);
        FM_LutConvert_wake();
    }
}

static void FM_cardJobCompleted(const struct FM_CardJobCompleted *event)
{
    (void)event;
    FM_LutConvert_wake();
}
FM_ON(FM_CardJobCompleted, FM_cardJobCompleted);

static int FM_drain(void *unused)
{
    (void)unused;
    FM_LutConvert_cancel();
    return FM_LutConvert_active();
}

struct x70_lifetime_drain FM_lutConvertDrain = {0, FM_drain, 0};


FM_STACK_TASK(FM_LutConvert_workerEntry, FM_TASK_STACK);
void FM_LutConvert_workerEntry(void *argument)
{
    const struct FM_LutConvertWorkerOps *ops = argument;
    for (;;) {
        if (FM_LutConvert_active()) {
            enum FM_LutConversionState result = ops->run();
            (void)x70_timer_stop(ops->timer);
            __atomic_store_n(&FM_LutConvertProbe.state, result, __ATOMIC_RELEASE);
        }
        if (!FM_Tasks_park(FM_lutConvertWorker, 0))
            return;
    }
}
