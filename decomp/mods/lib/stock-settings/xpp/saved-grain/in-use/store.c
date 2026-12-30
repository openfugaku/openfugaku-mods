/* The GRAIN EFFECT in use, which the dial's position decides: no stored value by profile is located on these bodies. */
#include "x70mod.h"
#include "../include/fm_saved_grain_store.h"

unsigned int setp_effective_get(unsigned int property);
unsigned int setp_apply_row(unsigned int property, unsigned int key);

bool FM_SavedGrainStore_holds(unsigned int row)
{
    return setp_effective_get(XPP_SETP_GRAIN) == row;
}

void FM_SavedGrainStore_set(unsigned int row)
{
    (void)setp_apply_row(XPP_SETP_GRAIN, row);
}
