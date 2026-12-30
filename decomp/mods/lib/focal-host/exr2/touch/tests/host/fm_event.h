/* touch.c's one subscription, called by name instead of from a linker range. */
#ifndef TOUCH_CHECK_FM_EVENT_H
#define TOUCH_CHECK_FM_EVENT_H
#define FM_ON(event, fn) void event##_deliver(void); void event##_deliver(void) { fn(); }
#endif
