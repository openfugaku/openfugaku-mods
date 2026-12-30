#include "fm_still_effect_availability.h"

/* A body without a still-effect mode adapter keeps its rows as before. */
__attribute__((weak)) unsigned int FM_Action_currentStillEffectModes(void)
{
    return 0;
}

int FM_Action_stillEffectModesAllow(unsigned int current_modes, unsigned int unavailable_modes)
{
    return !(current_modes & (unavailable_modes | FM_StillEffectMode_UNKNOWN));
}
