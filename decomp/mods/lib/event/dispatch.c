/* Synchronous subscriber delivery; declarations and context are in fm_event.h. */
#include "fm_event.h"

void FM_Event_dispatch(const FM_Subscriber *first, const FM_Subscriber *end,
                       const void *payload)
{
    for (; first != end; ++first) {
        ++first->counters->calls;
        ((void (*)(const void *))first->handler)(payload);
    }
}

void FM_Event_dispatchState(const FM_Subscriber *first, const FM_Subscriber *end)
{
    for (; first != end; ++first) {
        ++first->counters->calls;
        first->handler();
    }
}
