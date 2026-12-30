#include <assert.h>
#include "fm_event.h"

static unsigned int trace;
static void first(void) { trace = trace * 10 + 1; }
static void second(void) { trace = trace * 10 + 2; }
static void payload(const void *value) { trace = trace * 10 + *(const unsigned int *)value; }

int main(void)
{
    FM_EventCounters counters[3] = {{0}};
    const FM_Subscriber state[] = {{first, &counters[0], "first"},
                                   {second, &counters[1], "second"}};
    const FM_Subscriber occurrence[] = {{(void (*)(void))payload, &counters[2], "payload"}};
    unsigned int value = 3;
    FM_Event_dispatchState(state, state + 2);
    FM_Event_dispatch(occurrence, occurrence + 1, &value);
    FM_Event_dispatchState(state, state + 2);
    assert(trace == 12312);
    assert(counters[0].calls == 2);
    assert(counters[1].calls == 2);
    assert(counters[2].calls == 1);
    return 0;
}
