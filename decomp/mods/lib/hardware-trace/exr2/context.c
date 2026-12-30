#include "fm_trace_format.h"
#include "../include/fm_trace.h"
#include "x70_timer_clock.h"
#include "fm_tasks.h"
#include "target/fm_tasks_provider.h"
#include "x70mod.h"

X70_SHARED struct FM_TraceRing FM_TraceRings[FM_TRACE_CORES];
static X70_SHARED volatile unsigned armed;

int FM_Trace_active(void) { return armed != 0; }
void FM_Trace_arm(int enabled) { armed = enabled != 0; }

int FM_Trace_time(unsigned *tick, unsigned *timer)
{
    struct timer_clock_raw raw;
    if (FM_TimerClock_raw(&raw)) return 0;
    *tick = raw.tick / 10u;
    *timer = raw.count;
    return 1;
}

unsigned FM_Trace_context(unsigned *core)
{
    return FM_Tasks_providerNative(core);
}
