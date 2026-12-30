#ifndef FM_EVENT_H
#define FM_EVENT_H

/* The framework's boot deliveries, in arrival order: the earliest stock point
 * an event or work item may run at. The hook header declares the same names
 * for sources that do not include this one. */
#ifndef FM_PHASE_STARTUP
#define FM_PHASE_STARTUP 1
#define FM_PHASE_MAIN 2
#define FM_PHASE_OVERLAYS 3
#endif

/* The emitter specifies the task and locks when it declares an event. An
 * emitter with several call sites uses the most restrictive delivery. */
enum FM_EventContext {
    FM_EVENT_PRE_SCHEDULER,
    FM_EVENT_TASK,
    FM_EVENT_FLASHLOADER,
    FM_EVENT_TIMER_TASK,
    FM_EVENT_PROVIDER_STARTUP,
};

enum FM_EventPermission {
    FM_EVENT_MAY_BLOCK = 1,
    FM_EVENT_MAY_SCHEDULE = 2,
};

/* Private linker ABI. Startup providers and the image builder read the same
 * four-word record. The counter, label and startup slot are diagnostic data. */
typedef struct FM_EventCounters {
    unsigned int calls;
} FM_EventCounters;

typedef struct FM_Subscriber {
    void (*handler)(void);
    FM_EventCounters *counters;
    const char *name;
    unsigned int startup;
} FM_Subscriber;

#ifndef FM_EVENT_SECTION_
#if defined(__APPLE__)
#define FM_EVENT_SECTION_(event) "__DATA,__x70_ev"
#else
#define FM_EVENT_SECTION_(event) "fm_ev_" #event
#endif
#endif

#ifndef FM_EVENT_RECORD_
#define FM_EVENT_RECORD_
#endif

#ifndef FM_EVENT_RANGE_
#define FM_EVENT_RANGE_(event, side) extern const FM_Subscriber __##side##_fm_ev_##event[]
#endif

/* Where a subscription's record goes: the event's linker section by default. */
#ifndef FM_EVENT_PLACE_
#define FM_EVENT_PLACE_(event) \
    __attribute__((section(FM_EVENT_SECTION_(event)), used, aligned(__alignof__(FM_Subscriber))))
#endif

/* Where a subscription's call counter goes. An emitter's task can run on
 * either core and the dispatch increments the counter there, so it is shared
 * storage (X70_SHARED's section): a cached counter would share a line with
 * other storage that the other core's copy of the line overwrites. */
#ifndef FM_EVENT_COUNTER_PLACE_
#if defined(__APPLE__)
#define FM_EVENT_COUNTER_PLACE_ __attribute__((section("__DATA,__x70_shared")))
#else
#define FM_EVENT_COUNTER_PLACE_ __attribute__((section(".x70mod.shared.fm_counters")))
#endif
#endif

/* Anything a subscription needs besides its placed record; nothing by default. */
#ifndef FM_EVENT_SUBSCRIBE_
#define FM_EVENT_SUBSCRIBE_(event, record)
#endif

#define FM_EVENT_DECLARE_(event, context, permissions, stack, notice, startup) \
    _Static_assert((context) != FM_EVENT_PRE_SCHEDULER || !((permissions) & FM_EVENT_MAY_SCHEDULE), \
                   #event " cannot schedule work before the scheduler"); \
    enum { event##_context = (context), \
           event##_mayBlock = ((permissions) & FM_EVENT_MAY_BLOCK) != 0, \
           event##_maySchedule = ((permissions) & FM_EVENT_MAY_SCHEDULE) != 0, \
           event##_stack = (stack), event##_notice = (notice), event##_startup = (startup) }; \
    FM_EVENT_RANGE_(event, start); \
    FM_EVENT_RANGE_(event, stop)

/* A typed occurrence borrows its payload until emission returns. A handler
 * copies the part it needs before deferring. A zero stack bound leaves it
 * unpublished. State notifications point to the owner's revisioned query.
 * Invalidation and readiness notices name what the owner makes usable. */
#define FM_EVENT(event, context, locks, permissions, stack) \
    typedef void (*event##_Handler)(const struct event *); \
    static inline void event##_invoke(event##_Handler handler, const void *payload) \
    { handler(payload); } \
    FM_EVENT_DECLARE_(event, context, permissions, stack, 0, 0); \
    void event##_emit(const struct event *payload)

#define FM_STATE_EVENT(event, context, locks, permissions, stack, query) \
    FM_NOTICE_EVENT(event, context, locks, permissions, stack)

#define FM_NOTICE_EVENT(event, context, locks, permissions, stack) \
    typedef void (*event##_Handler)(void); \
    static inline void event##_invoke(event##_Handler handler, const void *payload) \
    { (void)payload; handler(); } \
    FM_EVENT_DECLARE_(event, context, permissions, stack, 1, 0); \
    void event##_emit(void)

#define FM_EVENT_DEFINE(event) \
    void event##_emit(const struct event *payload) \
    { FM_Event_dispatch(__start_fm_ev_##event, __stop_fm_ev_##event, payload); }

#define FM_NOTICE_EVENT_DEFINE(event) \
    void event##_emit(void) \
    { FM_Event_dispatchState(__start_fm_ev_##event, __stop_fm_ev_##event); }

/* Private entry points shared by the generated emitters and host provider. */
void FM_Event_dispatch(const FM_Subscriber *first, const FM_Subscriber *end, const void *payload);
void FM_Event_dispatchState(const FM_Subscriber *first, const FM_Subscriber *end);

#define FM_CAT_(a, b) a##b
#define FM_CAT(a, b) FM_CAT_(a, b)

/* Emits a typed subscription into the event's linker range. The emitter
 * calls subscribers inline, in link order, on its task under its locks.
 * A generated subscriber can reuse its owner's stable diagnostic label. */
#define FM_ON(event, fn) FM_ON_NAMED(event, fn, #fn)
#define FM_ON_NAMED(event, fn, label) \
    _Static_assert(__builtin_types_compatible_p(__typeof__(&(fn)), event##_Handler), \
                   #fn " does not match " #event "_Handler"); \
    static void FM_CAT(fm_event_proxy_, FM_CAT(event, FM_CAT(_, fn)))(const void *payload) \
    { event##_invoke(fn, payload); } \
    static FM_EventCounters FM_EVENT_COUNTER_PLACE_ FM_CAT(fm_on_counters_, FM_CAT(event, FM_CAT(_, fn))); \
    FM_EVENT_SUBSCRIBE_(event, FM_CAT(fm_on_, FM_CAT(event, FM_CAT(_, fn)))) \
    static const FM_Subscriber FM_CAT(fm_on_, FM_CAT(event, FM_CAT(_, fn))) \
        FM_EVENT_RECORD_ FM_EVENT_PLACE_(event) = { \
        event##_notice ? (void (*)(void))(fn) \
                       : (void (*)(void))FM_CAT(fm_event_proxy_, FM_CAT(event, FM_CAT(_, fn))), \
        &FM_CAT(fm_on_counters_, FM_CAT(event, FM_CAT(_, fn))), \
        (label), event##_startup }

/* The native startup providers still read these existing named ranges.
 * The fourth word identifies the provider delivery, not an event load phase. */
#define FM_STARTUP_RANGE_(event, point) \
    typedef void (*event##_Handler)(void); \
    static inline void event##_invoke(event##_Handler handler, const void *payload) \
    { (void)payload; handler(); } \
    FM_EVENT_DECLARE_(event, FM_EVENT_PROVIDER_STARTUP, 0, 0, 1, point)
FM_STARTUP_RANGE_(FM_BootSettings, 1);
FM_STARTUP_RANGE_(FM_BootScreenOn, 2);
FM_STARTUP_RANGE_(FM_BootBackground, 3);
#undef FM_STARTUP_RANGE_

#endif
