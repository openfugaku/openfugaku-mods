#ifndef FM_STILL_EFFECT_AVAILABILITY_H
#define FM_STILL_EFFECT_AVAILABILITY_H

#include <stdint.h>

enum FM_StillEffectMode {
    FM_StillEffectMode_RAW_ONLY = 1u << 0,
    FM_StillEffectMode_RAW_JPEG = 1u << 1,
    FM_StillEffectMode_CONTINUOUS = 1u << 2,
    FM_StillEffectMode_HEIF = 1u << 3,
    FM_StillEffectMode_UNKNOWN = 1u << 4,
};

unsigned int FM_Action_currentStillEffectModes(void);
int FM_Action_stillEffectModesAllow(unsigned int current_modes, unsigned int unavailable_modes);

/* Mode bits from the stock still settings. Bodies whose input block has another
 * layout read their own fields and pass them here. HEIF is a separate mode bit
 * for target adapters whose input model exposes it. */
static inline unsigned int FM_StillEffectModesFor(int ccd_raw, int cont_mode)
{
    unsigned int modes = 0;

    if (ccd_raw == 1)
        modes |= FM_StillEffectMode_RAW_ONLY;
    else if (ccd_raw == 2)
        modes |= FM_StillEffectMode_RAW_JPEG;
    else if (ccd_raw != 0)
        modes |= FM_StillEffectMode_UNKNOWN;

    if (cont_mode == 1)
        modes |= FM_StillEffectMode_CONTINUOUS;

    return modes;
}

#define FM_STILL_EFFECT_ACTION_ENABLED(name, unavailable_modes) \
    int name(uint32_t item) \
    { \
        (void)item; \
        return FM_Action_stillEffectModesAllow( \
            FM_Action_currentStillEffectModes(), (unavailable_modes)); \
    }

#define FM_STILL_EFFECT_MENU_STATUS(name, unavailable_modes) \
    enum FM_MenuStatus name(void) \
    { \
        return FM_Action_stillEffectModesAllow( \
                   FM_Action_currentStillEffectModes(), (unavailable_modes)) \
                   ? FM_MenuStatus_ENABLED \
                   : FM_MenuStatus_DISABLED; \
    }

#endif
