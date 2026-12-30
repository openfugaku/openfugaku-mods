#define FM_ON(event, subscriber) static void (*const boot_settings)(void) = subscriber
/* The test reads the saved section; nothing subscribes to a style change. */
#define FM_NOTICE_EVENT(event, context, locks, permissions, stack) void event##_emit(void)
#define FM_NOTICE_EVENT_DEFINE(event) void event##_emit(void) {}
