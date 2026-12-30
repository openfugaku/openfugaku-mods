#ifndef FM_TRACE_FORMAT_H
#define FM_TRACE_FORMAT_H

enum FM_TraceEvent {
#define FM_TRACE_EVENT(number, name) FM_TRACE_##name = number,
#include "trace_events.def"
#undef FM_TRACE_EVENT
};

/* One epoch per 10 ms. The upper half of phase holds native task context.
 * Each CPU writes its own ring with local interrupts masked. Publish count
 * only after a complete record. A reader leaves one moving slot unused. */
struct FM_TraceStamp { unsigned tick, phase, code, value; };
_Static_assert(sizeof(struct FM_TraceStamp) == 16, "trace wire size");

static inline struct FM_TraceStamp FM_Trace_stamp(unsigned tick, unsigned timer,
                                                 unsigned task, unsigned event,
                                                 unsigned detail, unsigned value)
{
    return (struct FM_TraceStamp){tick, timer | task << 16,
                                 event << 24 | (detail & 0xffffffu), value};
}

/* The caller selects a recorder at build time. Ordinary builds evaluate
 * neither arguments nor a branch for these observation points. */
void FM_Trace_mark(unsigned event, unsigned detail, unsigned value);
#if FM_CAPTURE_PROGRESS
#define FM_TRACE_OBSERVE(name, a, b) FM_Trace_mark(FM_TRACE_##name, (a), (b))
#else
#define FM_TRACE_OBSERVE(name, a, b) ((void)0)
#endif

#endif
