/* Entry hooks for the settings gates. The builder reads each entry's
 * displaced words from the selected image; no gate names a word. */
#include "x70mod.h"
#include "fm_event.h"
#include "settings_gates.h"
#include "x70mod_target.h"

/* Translate-form bodies only; the others keep settings_hooks.S. */
#if X70MOD_SETTINGS_TRANSLATE_FORM == 1

FM_HOOK_ENTRY(ui_setting_availability, fm_settings_availability_gate);
FM_HOOK_ENTRY(ui_apply_setting, fm_settings_apply_gate);
FM_HOOK_ENTRY(ui_setting_set_current_profile_value, fm_settings_profile_gate);
FM_HOOK_ENTRY(overlay_choice_setting_available, fm_settings_override_gate);
FM_HOOK_ENTRY(ui_setting_lookup_available, fm_settings_lookup_gate);
FM_HOOK_ENTRY(ui_menu_update_input_state, fm_settings_input_gate);
FM_HOOK_ENTRY(ui_translate_setting_value, fm_settings_translate_gate);

static void profile_ready(void)
{
    fm_settings_profile_ready = 1;
}
FM_ON(FM_BootScreenOn, profile_ready);

#endif
