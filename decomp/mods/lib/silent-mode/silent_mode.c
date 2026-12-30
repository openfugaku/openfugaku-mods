#include "fm_silent_mode.h"

int FM_SilentMode_hold(struct FM_SilentModeHold *hold, uint32_t code, unsigned phase, uint32_t ticks10ms)
{
    const int own = code == FM_SILENT_MODE_KEY;
    if (own && phase == FM_SILENT_MODE_PRESS) {
        hold->pressedAt = ticks10ms;
        hold->armed = 1;
        return 0;
    }
    if (!hold->armed || (!own && code >> 12 != FM_SILENT_MODE_SYSTEM))
        return 0;
    if (own && phase == FM_SILENT_MODE_RELEASE)
        hold->armed = 0;
    return ticks10ms - hold->pressedAt >= FM_SILENT_MODE_HOLD_TICKS;
}

int FM_SilentMode_setting(int on, int setting, int *value)
{
    if (!on || setting != FM_SILENT_MODE_MANNER)
        return 0;
    *value = 1;
    return 1;
}

int FM_SilentMode_shutterType(int manner, int type)
{
    return manner == 1 && type >= 0 && type < FM_SILENT_MODE_SHUTTER_TYPES ? FM_SILENT_MODE_ELECTRONIC : type;
}
