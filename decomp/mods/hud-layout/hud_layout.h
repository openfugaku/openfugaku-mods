/* HUD LAYOUT's saved choice. */
#ifndef HUD_LAYOUT_H
#define HUD_LAYOUT_H

#include "choices.h"

#define HUD_LAYOUT_ENUM(value, caption, saved, help) value,
enum { FM_HUD_LAYOUT_CHOICES(HUD_LAYOUT_ENUM) HUD_LAYOUTS };
#undef HUD_LAYOUT_ENUM

extern volatile int hud_layout_phone;
extern struct x70_settings_file hud_layout_settings;

/* Decode without publishing so the first frame can use the boot copy. */
int hud_layout_value(const char *text, int length);

/* Screen-on: sets hud_layout_phone from the SD boot loader's copy of
 * SETTINGS.JSN and returns 0, or a negative error with nothing set. */
int hud_layout_boot_copy(void);

/* "Stock" or "Phone", any case: 0 or 1; anything else -1. */
static inline int hud_layout_parse(const char *value)
{
#define HUD_LAYOUT_NAME(value, caption, saved, help) [value] = saved,
    static const char *const names[HUD_LAYOUTS] = {FM_HUD_LAYOUT_CHOICES(HUD_LAYOUT_NAME)};
#undef HUD_LAYOUT_NAME
    int which, i;
    for (which = 0; which < HUD_LAYOUTS; ++which) {
        for (i = 0; names[which][i] && (value[i] | 32) == names[which][i]; ++i)
            ;
        if (!names[which][i] && !value[i])
            return which;
    }
    return -1;
}

#endif
