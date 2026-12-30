#ifndef CARDIO_HOST_FM_EVENT_H
#define CARDIO_HOST_FM_EVENT_H
#include "x70mod.h"
enum FM_EventContext { FM_EVENT_ATOMIC = 1, FM_EVENT_TASK = 2 };
#define FM_EVENT(event, context, locks, permissions, stack) \
    typedef void (*event##_Handler)(const struct event *); \
    enum { event##_context = context, event##_stack = stack, event##_state = 0 }; \
    void event##_emit(const struct event *payload)
#define FM_STATE_EVENT(event, context, locks, permissions, stack, query) void event##_emit(void)
#define FM_NOTICE_EVENT(event, context, locks, permissions, stack) void event##_emit(void)
void cardio_host_event(const void *payload);
/* The tests observe completions; job starts are not recorded. */
#define cardio_host_FM_CardJobCompleted cardio_host_event
static inline void cardio_host_FM_CardJobStarted(const void *payload) { (void)payload; }
static inline void cardio_host_FM_CardioPacerAdded(const void *payload) { (void)payload; }
#define FM_EVENT_DEFINE(event) \
    void event##_emit(const struct event *payload) { cardio_host_##event(payload); }
#define FM_NOTICE_EVENT_DEFINE(event) void event##_emit(void) {}
#endif
