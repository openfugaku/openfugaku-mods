#include <assert.h>
#include "film_live_override.h"

static int low_active = 1, high_active;
static int low(void) { return low_active; }
static int high(void) { return high_active; }
static unsigned int word(unsigned int address, unsigned int value)
{ return address ^ value; }
static void observe(unsigned int address, unsigned int value)
{ (void)address; (void)value; }

int main(void)
{
    const struct film_live_override low_policy = {.priority = 10, .active = low, .word = word};
    const struct film_live_override high_policy = {.priority = 20, .active = high, .word = word, .observe = observe};
    const struct film_live_override duplicate_priority = {.priority = 10, .active = high, .word = word};
    const struct film_live_override invalid = {.priority = 30, .active = low};
    struct film_live_override_state a = {0}, b = {0}, duplicate = {0};
    assert(film_live_override_selected() == 0);
    assert(!film_live_override_has_observers());
    assert(film_register_live_override(0, &a) == -16);
    assert(film_register_live_override(&invalid, &a) == -16);
    assert(film_register_live_override(&low_policy, 0) == -16);
    assert(film_register_live_override(&low_policy, &a) == 0);
    assert(film_register_live_override(&low_policy, &a) == -16);
    assert(film_register_live_override(&duplicate_priority, &duplicate) == -16);
    assert(duplicate.policy == 0 && duplicate.next == 0);
    assert(film_register_live_override(&high_policy, &b) == 0);
    assert(film_live_override_has_observers());
    assert(film_live_override_selected() == &low_policy);
    high_active = 1;
    assert(film_live_override_selected() == &high_policy);
    low_active = 0;
    assert(film_live_override_selected() == &high_policy);
    high_active = 0;
    assert(film_live_override_selected() == 0);
    assert(film_live_override_first() == &b && b.next == &a && a.next == 0);
    return 0;
}
