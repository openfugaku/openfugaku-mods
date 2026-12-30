#include "x70mod.h"
#include "fm_event.h"
#include "x70mod_target.h"

/* Translate-form bodies mark readiness in hooks.c. */
#if X70MOD_SETTINGS_TRANSLATE_FORM != 1

extern void x70_settings_profile_ready(void);
X70_SHARED void (*x70_settings_profile_ready_target)(void);

static void x70_settings_profile_boot(void)
{
    x70_settings_profile_ready_target = x70_settings_profile_ready;
}
FM_ON(FM_BootScreenOn, x70_settings_profile_boot);
#endif
