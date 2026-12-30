#include "fm_trace.h"
#include "fm_critical_sections.h"

void FM_Trace_start(unsigned core, struct FM_TraceStamp *entries, unsigned capacity)
{
    if (core >= FM_TRACE_CORES || !entries || capacity < 2 || (capacity & (capacity - 1))) return;
    struct FM_TraceRing *ring = &FM_TraceRings[core];
    if (ring->entries) return;
    ring->capacity = capacity;
    FM_Critical_publish();
    ring->entries = entries;
}

struct FM_TraceStamp *FM_Trace_stop(unsigned core)
{
    if (core >= FM_TRACE_CORES) return 0;
    struct FM_TraceRing *ring = &FM_TraceRings[core];
    struct FM_TraceStamp *entries = ring->entries;
    ring->entries = 0;
    FM_Critical_publish();
    return entries;
}

void FM_Trace_mark(unsigned event, unsigned detail, unsigned value)
{
    if (!FM_Trace_active()) return;
    FM_CriticalToken key = FM_Critical_localEnter();
    unsigned core, tick, timer, task = FM_Trace_context(&core);
    if (core < FM_TRACE_CORES) {
        struct FM_TraceRing *ring = &FM_TraceRings[core];
        unsigned n = ring->count;
        if (ring->entries && FM_Trace_time(&tick, &timer)) {
            ring->entries[n & (ring->capacity - 1)] =
                FM_Trace_stamp(tick, timer, task, event, detail, value);
            FM_Critical_publish();
            ring->count = n + 1;
        } else {
            ++ring->dropped;
        }
    }
    FM_Critical_localLeave(key);
}
