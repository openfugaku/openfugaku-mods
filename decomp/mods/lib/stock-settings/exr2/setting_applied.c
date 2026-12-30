/* FM_SettingApplied from stock ui_apply_setting.
 *
 * The function's final call stores the new value in the profile. Replace that
 * call, run it first, then publish the setting and the stored value. This is
 * the one path every stock menu, Q/Fn picker and setting owner uses. Recipes
 * uses it too, for the white balance of a recipe it applies (its other fields
 * are profile writes, which do not emit): a subscriber that saves the user's
 * edits must ignore events from its own apply. */
#include "x70mod.h"
#include "fm_event.h"
#include "../include/fm_setting_applied.h"
#include "stock_settings_exr2_target.generated.h"

extern void ui_apply_setting(unsigned int setting, unsigned int value_code);
extern void ui_update_setting_value_snapshot(int action, unsigned int setting_id);
extern int ui_profile_setting_read(int id, int index, int use_default, int sub);

FM_EVENT_DEFINE(FM_SettingApplied);

static void setting_applied(int action, unsigned int setting)
{
    struct FM_SettingApplied applied;
    ui_update_setting_value_snapshot(action, setting);
    applied.setting = setting;
    applied.value = ui_profile_setting_read(setting, 0, 0, STOCK_SETTINGS_EXR2_CUSTOM_SLOT_LIVE_PROFILE);
    FM_SettingApplied_emit(&applied);
}

FM_HOOK_CALL(ui_apply_setting, ui_update_setting_value_snapshot, 1, setting_applied);
