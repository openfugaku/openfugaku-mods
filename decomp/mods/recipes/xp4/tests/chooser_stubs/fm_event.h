#ifndef CHOOSER_STUBS_FM_EVENT_H
#define CHOOSER_STUBS_FM_EVENT_H
#define FM_ON(event, fn)
#define FM_PHASE_STARTUP 1
#define FM_PHASE_MAIN 2
#define FM_PHASE_OVERLAYS 3
#define FM_CAT_(a, b) a##b
#define FM_CAT(a, b) FM_CAT_(a, b)
#define FM_EVENT_COUNTER_PLACE_
typedef struct FM_EventCounters { int unused; } FM_EventCounters;
#endif