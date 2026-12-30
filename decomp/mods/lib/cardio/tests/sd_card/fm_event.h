/* The mod event declarations, delivered through a table the test owns instead
 * of the linker sections of a camera build. */
#ifndef SD_CARD_HOST_FM_EVENT_H
#define SD_CARD_HOST_FM_EVENT_H
#include "../../../event/include/fm_event.h"
void host_subscribe(const char *event, void (*handler)(const void *));
void host_emit(const char *event, const void *payload);
#undef FM_EVENT_DEFINE
#undef FM_NOTICE_EVENT_DEFINE
#undef FM_ON
#define FM_EVENT_DEFINE(event) \
    void event##_emit(const struct event *payload) { host_emit(#event, payload); }
#define FM_NOTICE_EVENT_DEFINE(event) void event##_emit(void) { host_emit(#event, 0); }
#define FM_ON(event, fn) \
    static void FM_CAT(host_call_, FM_CAT(event, fn))(const void *payload) { event##_invoke(fn, payload); } \
    __attribute__((constructor)) static void FM_CAT(host_on_, FM_CAT(event, fn))(void) \
    { host_subscribe(#event, FM_CAT(host_call_, FM_CAT(event, fn))); }
#endif
