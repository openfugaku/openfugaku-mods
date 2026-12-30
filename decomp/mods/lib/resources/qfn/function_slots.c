/* Typed settings projection supplied by the selected native table adapter. */
#include "x70_function_slots.h"
#include "x70_qfn.h"
static const unsigned short *members;
static unsigned int member_count;

int x70_qfn_function_slots_register(const unsigned short *offsets, unsigned int count)
{
    unsigned int i, j;
    if (!offsets || !count || count > X70_QFN_BUTTONS) return -22;
    for (i = 0; i < count; ++i) {
        if (offsets[i] % __alignof__(x70_action_t) ||
            offsets[i] + sizeof(x70_action_t) > sizeof(settings_controls_function_t)) return -22;
        for (j = 0; j < i; ++j) if (offsets[i] == offsets[j]) return -22;
    }
    members = offsets;
    member_count = count;
    return 0;
}

x70_action_t *x70_qfn_function_slot(settings_controls_function_t *values,unsigned int slot)
{
    return values && members && slot < member_count ?
        (x70_action_t *)((char *)values + members[slot]) : 0;
}
