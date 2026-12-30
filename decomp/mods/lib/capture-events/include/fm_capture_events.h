#ifndef FM_CAPTURE_EVENTS_H
#define FM_CAPTURE_EVENTS_H

#include "fm_critical_sections.h"

/* One sector per snapshot. The USB reader checks the sequence on both
 * sides of the read and every retained event's own sequence. */
struct FM_CaptureEventRecord { unsigned sequence, tick, stage_detail, value; };
struct FM_CaptureJournal {
    unsigned magic;
    volatile unsigned sequence, stage;
    unsigned exposures, waiting, invalid;
    struct FM_CaptureEventRecord events[30];
    unsigned worker, checksum;
};
_Static_assert(sizeof(struct FM_CaptureJournal) == 512, "capture snapshot wire size");
/* The provider owns cross-core placement. */
extern struct FM_CaptureJournal FM_CaptureLog;
extern FM_CriticalLock FM_CaptureGuard;
extern volatile unsigned FM_CaptureRows[2];

enum FM_CaptureEvent {
    FM_CAPTURE_HALF = 1, FM_CAPTURE_HALF_DONE, FM_CAPTURE_FOCUS,
    FM_CAPTURE_EXPOSE = 10, FM_CAPTURE_RESERVE, FM_CAPTURE_RESERVED,
    FM_CAPTURE_WAIT = 20, FM_CAPTURE_WAKE,
    FM_CAPTURE_PROCESS = 30, FM_CAPTURE_REUSE, FM_CAPTURE_PROCESSED, FM_CAPTURE_REJECTED,
    FM_CAPTURE_PREVIEW = 40, FM_CAPTURE_PRIMARY, FM_CAPTURE_THUMBNAIL,
    FM_CAPTURE_CALLBACK, FM_CAPTURE_RESULT, FM_CAPTURE_RETRY, FM_CAPTURE_FAILED,
    FM_CAPTURE_INVALID_MESSAGE = 49,
    FM_CAPTURE_WRITE = 50, FM_CAPTURE_WRITTEN, FM_CAPTURE_WRITE_ERROR
};

typedef void (*FM_CaptureObserver)(unsigned stage, unsigned detail, unsigned value);
void FM_CaptureObserve(FM_CaptureObserver observer);
unsigned FM_CaptureTicks(void);
#endif
