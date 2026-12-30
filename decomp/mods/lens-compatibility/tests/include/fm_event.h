#ifndef FM_EVENT_H
#define FM_EVENT_H

/* Bind the real feature's one subscriber without a host linker script. */
#define FM_EVENT(event, context, locks, permissions, stack) \
    void event##_emit(const struct event *payload)

#define FM_ON(event, subscriber) \
    void event##_emit(const struct event *payload) { subscriber(payload); } \
    typedef void event##_bound

#endif
