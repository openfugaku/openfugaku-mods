#include "fm_burst_window.h"

static unsigned int step(const struct FM_BurstTiming *timing)
{
    return timing->exposure > timing->period ? timing->exposure : timing->period;
}

static unsigned int first_step(const struct FM_BurstTiming *timing)
{
    unsigned int normal = step(timing);
    return timing->first_period > normal ? timing->first_period : normal;
}

static int inside(const struct FM_BurstTiming *timing, unsigned int since)
{
    return since < timing->duration && timing->inside <= timing->duration - since;
}

void FM_BurstWindow_begin(struct FM_BurstWindow *window, const struct FM_BurstTiming *timing,
                          unsigned int *starts, unsigned int capacity)
{
    window->timing = *timing;
    window->starts = starts;
    window->capacity = capacity;
    window->first = 0;
    window->opened = 0;
}

void FM_BurstWindow_open(struct FM_BurstWindow *window, unsigned int now)
{
    unsigned int index = window->opened, first = first_step(&window->timing);
    if (!index) window->first = now;
    if (index == 1 && window->timing.first_period && now - window->first > first)
        window->first = window->starts[0] = now - first;
    window->starts[index % window->capacity] = now;
    __sync_synchronize();
    window->opened = index + 1;
}

int FM_BurstWindow_holds(const struct FM_BurstWindow *window, unsigned int index)
{
    unsigned int opened = window->opened;
    __sync_synchronize();
    if (index >= opened || opened - index > window->capacity) return -116;
    return inside(&window->timing, window->starts[index % window->capacity] - window->first);
}

int FM_BurstWindow_isLast(const struct FM_BurstWindow *window, unsigned int now)
{
    return !inside(&window->timing, now - window->first + step(&window->timing));
}

unsigned int FM_BurstWindow_elapsed(const struct FM_BurstWindow *window, unsigned int now)
{
    unsigned int since = window->opened ? now - window->first : 0;
    return since < window->timing.duration ? since : window->timing.duration;
}

int FM_BurstWindow_fitsTwo(const struct FM_BurstTiming *timing)
{
    return inside(timing, first_step(timing));
}
