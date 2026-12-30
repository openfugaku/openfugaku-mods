/* Shared registration and arbitration; processor adapters own publication. */
#include "x70mod.h"
#include "film_live_override.h"

X70_SHARED static struct film_live_override_state *policies;
X70_SHARED static unsigned int has_observers;

int film_register_live_override(const struct film_live_override *policy,
                                struct film_live_override_state *state)
{
    struct film_live_override_state *p;
    if (!policy || !state || !policy->active || state->policy ||
        (!policy->word && !policy->snapshot) ||
        ((policy->snapshot == 0) != (policy->snapshot_word == 0)))
        return -16;
    for (p = policies; p; p = p->next)
        if (p == state || p->policy->priority == policy->priority) return -16;
    state->policy = policy;
    state->next = policies;
    policies = state;
    if (policy->observe) has_observers = 1;
    return 0;
}

const struct film_live_override *film_live_override_selected(void)
{
    const struct film_live_override *selected = 0;
    struct film_live_override_state *p;
    for (p = policies; p; p = p->next)
        if ((!selected || p->policy->priority > selected->priority) && p->policy->active())
            selected = p->policy;
    return selected;
}

struct film_live_override_state *film_live_override_first(void) { return policies; }
int film_live_override_has_observers(void) { return has_observers != 0; }
