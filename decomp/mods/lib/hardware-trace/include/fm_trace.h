#ifndef FM_TRACE_H
#define FM_TRACE_H

#include "fm_trace_format.h"

struct FM_TraceRing {
    struct FM_TraceStamp *entries;
    unsigned capacity, count, dropped;
};

enum { FM_TRACE_CORES = 2 };
extern struct FM_TraceRing FM_TraceRings[FM_TRACE_CORES];
void FM_Trace_start(unsigned core, struct FM_TraceStamp *entries, unsigned capacity);
/* Unpublish a core's entries before their memory goes back. A mark already
 * past the check may still write the old entries: free them only after the
 * other core has had time to leave FM_Trace_mark. Returns the old entries. */
struct FM_TraceStamp *FM_Trace_stop(unsigned core);
unsigned FM_Trace_context(unsigned *core);
int FM_Trace_time(unsigned *tick, unsigned *timer);
void FM_Trace_arm(int armed);
int FM_Trace_active(void);

#endif
