#include "fm_register_filters.h"

int FM_Development_insertFilter(struct still_register_filter_state **link,
                                const struct still_register_filter *filter,
                                struct still_register_filter_state *state)
{
    if (!filter || !state || !filter->active || state->filter)
        return STILL_REGISTERS_REFUSED;
    while (*link)
        link = &(*link)->next;
    state->filter = filter;
    state->next = 0;
    *link = state;
    return 0;
}

int FM_Development_beginCopy(struct still_register_filter_state *filters, int table, void *base)
{
    struct still_register_filter_state *p;
    int filtered = 0;
    for (p = filters; p; p = p->next) {
        p->selected = p->filter->active() != 0;
        if (p->selected && p->filter->word)
            filtered = 1;
    }
    for (p = filters; p; p = p->next)
        if (p->selected && p->filter->before)
            p->filter->before(table, base);
    return filtered;
}

unsigned int FM_Development_filterWord(struct still_register_filter_state *filters,
                                       volatile unsigned int *address, unsigned int value)
{
    struct still_register_filter_state *p;
    for (p = filters; p; p = p->next)
        if (p->selected && p->filter->word)
            value = p->filter->word(address, value);
    return value;
}

void FM_Development_endCopy(struct still_register_filter_state *filters, int table, void *base)
{
    struct still_register_filter_state *p;
    for (p = filters; p; p = p->next)
        if (p->selected && p->filter->after)
            p->filter->after(table, base);
}
