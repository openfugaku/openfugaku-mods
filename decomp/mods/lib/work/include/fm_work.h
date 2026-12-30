#ifndef FM_WORK_H
#define FM_WORK_H

#include "fm_event.h"

/* Work: a function run later on the stock timer context, outside the
 * emitter's context. Work items are static and live in their own linker
 * section, so draining needs no list or lock. The scheduler keeps each
 * item's pending and deadline words in its session block, indexed by the
 * record's position, so the records stay read-only. */
typedef struct FM_Work {
    void (*run)(void);
    FM_EventCounters *counters;
    const char *name;
    unsigned int phase;
} FM_Work;

/* The linker collects every item for the image's drain. Mach-O needs a
 * segment name; host builds substitute the array instead. */
#if defined(__APPLE__)
#define FM_WORK_SECTION_ "__DATA,__x70_work"
#else
#define FM_WORK_SECTION_ "fm_work"
#endif

#define FM_WORK_DEFINE(name, fn, phase) \
    static FM_EventCounters FM_EVENT_COUNTER_PLACE_ FM_CAT(fm_work_counters_, name); \
    _Static_assert((phase) >= FM_PHASE_STARTUP && (phase) <= FM_PHASE_OVERLAYS, #name ": invalid phase"); \
    static const FM_Work name __attribute__((section(FM_WORK_SECTION_), used, aligned(__alignof__(FM_Work)))) = { \
        fn, &FM_CAT(fm_work_counters_, name), #name, phase }

/* The body wiring supplies the lifetime drain registration and the stopping
 * query from its unlayered lifetime code, the way it supplies the tasks
 * holder. The adapter runs at BootSettings, before the screen-on preparation. */
typedef int (*FM_WorkDrain)(void *context);
struct FM_WorkWiring {
    int (*registerDrain)(FM_WorkDrain drain, void *context);
    int (*stopping)(void);
};
void FM_Work_setWiring(const struct FM_WorkWiring *wiring);

/* Registers the lifetime drain once per activation. 1 usable. */
int FM_Work_prepare(void);
int FM_Work_ready(void);

/* Mark work pending and arm the shared one-shot timer if idle. Task context,
 * either core. 1 newly pending, 0 already pending, negative refused. */
int FM_Work_schedule(const FM_Work *work);
/* As above, after ms; rescheduling replaces the pending delay. */
int FM_Work_scheduleAfter(const FM_Work *work, unsigned int ms);
void FM_Work_cancel(const FM_Work *work);

/* Subscribe work to a payload-free state event. */
#define FM_ON_WORK(event, work) \
    _Static_assert(event##_notice, #event " is an occurrence: use FM_ON"); \
    _Static_assert(event##_maySchedule, #event " does not permit scheduling work"); \
    static void FM_CAT(fm_on_work_, FM_CAT(event, FM_CAT(_, work)))(void) \
    { (void)FM_Work_schedule(&(work)); } \
    FM_ON(event, FM_CAT(fm_on_work_, FM_CAT(event, FM_CAT(_, work))))

#endif
