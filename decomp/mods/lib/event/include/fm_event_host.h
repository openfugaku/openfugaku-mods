#ifndef FM_EVENT_HOST_H
#define FM_EVENT_HOST_H

/* Linker records must stay adjacent even in instrumented host builds. */
#if defined(__clang__)
#define FM_EVENT_RECORD_ __attribute__((no_sanitize("address")))
#endif

#ifdef __APPLE__
#include <stddef.h>
#include <stdlib.h>
/* No <string.h>: the builder infers lib/event's libraries from its public
 * headers, and that one would link lib/libc into every image with an event. */

/* Mach-O limits a section name to 16 bytes, shorter than most event names, so
 * a Mach-O host build gives each event a range in memory instead: every
 * subscription appends its record from a constructor, in link order. */
static inline void FM_EventHost_append(const void **start, const void **stop,
                                       const void *record, size_t size)
{
    size_t count = (size_t)((const char *)*stop - (const char *)*start) / size;
    char *grown = realloc((void *)*start, (count + 1) * size);
    if (!grown)
        abort();
    __builtin_memcpy(grown + count * size, record, size);
    *start = grown;
    *stop = grown + (count + 1) * size;
}

#define FM_EVENT_RANGE_(event, side) \
    __attribute__((weak)) const struct FM_Subscriber *__##side##_fm_ev_##event = NULL
#define FM_EVENT_PLACE_(event) __attribute__((used))
#define FM_EVENT_SUBSCRIBE_(event, record) \
    static const FM_Subscriber record; \
    __attribute__((constructor)) static void FM_CAT(record, _subscribe)(void) \
    { \
        const void *start = __start_fm_ev_##event, *stop = __stop_fm_ev_##event; \
        FM_EventHost_append(&start, &stop, &record, sizeof record); \
        __start_fm_ev_##event = start; \
        __stop_fm_ev_##event = stop; \
    }
#else
/* ELF uses the firmware section names and its default start/stop symbols.
 * An ELF link defines an event's start/stop symbols only when a subscriber
 * puts a record in its section; weak symbols give an empty range without one. */
#define FM_EVENT_RANGE_(event, side) \
    extern const FM_Subscriber __##side##_fm_ev_##event[] __attribute__((weak))
#endif

#endif
