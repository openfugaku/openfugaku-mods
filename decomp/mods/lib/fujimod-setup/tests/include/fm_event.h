#ifndef FM_EVENT_H
#define FM_EVENT_H

#define FM_EVENT_TASK 2
#define FM_PHASE_OVERLAYS 3
#define FM_STATE_EVENT(event, context, locks, permissions, stack, query) void event##_emit(void)
#define FM_NOTICE_EVENT(event, context, locks, permissions, stack) void event##_emit(void)
#define FM_NOTICE_EVENT_DEFINE(event)
/* lib/event/work: the host test keeps the scheduled work and runs it. */
typedef struct FM_Work { void (*fn)(void); } FM_Work;
#define FM_WORK_DEFINE(name, fn, phase) static const FM_Work name = {fn}
int FM_Work_schedule(const FM_Work *work);
int FM_Work_scheduleAfter(const FM_Work *work, unsigned int ms);
void FM_Work_cancel(const FM_Work *work);
/* The host test runs a boot subscriber through its pointer. */
#define FM_ON(event, fn) void (*const event##_##fn)(void) = fn

#endif
