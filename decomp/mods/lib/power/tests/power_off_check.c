#include "fm_power.h"

#include <assert.h>

static unsigned int calls;

static void first(void) { calls = calls * 10u + 1u; }
static void second(void) { calls = calls * 10u + 2u; }
FM_ON(FM_PowerOffStarting, first);
FM_ON(FM_PowerOffStarting, second);

int main(void)
{
    FM_PowerOffStarting_emit();
    assert(calls == 12u);
    return 0;
}
