#include "fm_still_effect_availability.h"
#include "fm_still_effect_mode_facts.h"

#ifdef FM_STILL_EFFECT_CCD_RAW_OFFSET
extern const unsigned char ui_input_settings[];

static int32_t field(unsigned int offset)
{
    return *(const int32_t *)(ui_input_settings + offset);
}

unsigned int FM_Action_currentStillEffectModes(void)
{
    return FM_StillEffectModesFor(field(FM_STILL_EFFECT_CCD_RAW_OFFSET),
        field(FM_STILL_EFFECT_CONT_MODE_OFFSET));
}
#endif
