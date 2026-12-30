#include <assert.h>
#include "fm_trace.h"
#include "fm_critical_sections.h"

struct FM_TraceRing FM_TraceRings[FM_TRACE_CORES];
static unsigned cpu, masked, fail, enabled;
static struct FM_TraceStamp slots[2][4];
int FM_Trace_active(void) { return enabled; }
unsigned FM_Trace_context(unsigned *core) { *core = cpu; return 28; }
FM_CriticalToken FM_Critical_localEnter(void) { assert(!masked); masked = 1; return 7; }
void FM_Critical_localLeave(FM_CriticalToken key) { assert(masked && key == 7); masked = 0; }
void FM_Critical_publish(void) {}
int FM_Trace_time(unsigned *tick, unsigned *timer)
{
    assert(masked);
    *tick = 4;
    *timer = 10;
    return !fail;
}

int main(void)
{
    struct FM_TraceRing *ring = FM_TraceRings;
    FM_Trace_start(0, slots[0], 3);
    assert(!ring->entries);
    FM_Trace_start(0, slots[0], 4);
    FM_Trace_start(0, slots[1], 4);
    FM_Trace_mark(FM_TRACE_write, 1, 5);
    assert(!ring->count && !masked);
    enabled = 1;
    for (unsigned i = 0; i < 6; ++i) FM_Trace_mark(FM_TRACE_write, 0xab000003, i);
    assert(ring->count == 6 && slots[0][1].value == 5 && slots[0][2].value == 2);
    assert(slots[0][1].code == 0x04000003 && slots[0][1].phase == (28u << 16 | 10));
    cpu = 1;
    FM_Trace_start(1, slots[1], 4);
    fail = 1;
    FM_Trace_mark(FM_TRACE_rows_begin, 0, 0);
    assert(ring[1].dropped == 1 && !ring[1].count);
    fail = 0;
    FM_Trace_mark(FM_TRACE_rows_end, 0, 0);
    assert(ring[1].count == 1 && ring->count == 6 && !masked);
    assert(FM_Trace_stop(1) == slots[1] && !ring[1].entries && !FM_Trace_stop(1) && !FM_Trace_stop(2));
    FM_Trace_mark(FM_TRACE_rows_end, 0, 0);
    assert(ring[1].dropped == 2 && ring[1].count == 1 && !masked);
    FM_Trace_start(1, slots[1], 4);
    assert(ring[1].entries == slots[1] && ring[1].count == 1);
    return 0;
}
