/* A bracket of custom settings, as the camera's development takes it. */
#include "fm_setting_bracket.h"

struct FM_BracketSettings FM_SettingBracket_plan(bool on, const unsigned char *slots, unsigned int count,
                                                 unsigned int saved)
{
    if (count > FM_BRACKET_MAX_LATER)
        count = FM_BRACKET_MAX_LATER;
    struct FM_BracketSettings settings = {.on = on, .count = (uint8_t)count};
    for (unsigned int i = 0; i < FM_BRACKET_MAX_LATER; ++i) {
        const unsigned int slot = i < count ? slots[i] : 0;
        settings.later[i] = slot && slot <= saved ? (int8_t)(slot - 1) : FM_BRACKET_SHOT_SETTINGS;
    }
    return settings;
}
