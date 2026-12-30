/* Additional stock effects after a committed setting write. */
#include "fm_stock_settings_exr2.h"
#include "fm_stock_action_facts.h"
#include "api.h"
#include "ui/record/ui_input_settings.h"

extern void ui_apply_available_view_mode(int record_mode);

#define RECORD_SNAPSHOT_PARAMETER 0x56

void FM_StockSettingsExr2_applied(unsigned int setting, bool in_setup)
{
#if !FM_STOCK_QUALITY_NAME_COUNT
    if (setting == FM_STOCK_SETTING_QUALITY) {
        /* Unqualified targets retain their native action's publication. */
        ui_save_electronic_zoom_setting2c6_and_snapshot888();
        ui_apply_record_focus_preferences();
    }
#endif
    if (setting == FM_STOCK_SETTING_REC_VIEW) {
        /* IMAGE DISP. is saved separately from REC's active view mode.
         * Stock's availability mapper at 0x906640 publishes that input. Like
         * stock's menu dispatch (ui_menu_update_input_state), only swap the
         * input snapshot: REC rebuilds its parameters from it when it
         * resumes. A REC parameter request from SET-UP is never completed,
         * so its event reference (0x20d0000) would block every later key. */
        ui_apply_available_view_mode(ui_input_settings.record_mode);
        ui_input_swap_state(0);
    }
    /* Some SET-UP values live in the record snapshot (color space, the
     * file-name prefix, shutter sound and volume, video out and the LCD/EVF
     * word). Stock re-derives them on its category return, through
     * ui_refresh_record_settings_for_changed_mode (0x009118bc), which calls
     * ui_apply_record_mode_settings (0x009112e4); the rail handler takes the
     * same pending gate at 0x00fd957c. */
    if (in_setup &&
        *(const volatile unsigned int *)FM_STOCK_MODE_ADDRESS == FM_STOCK_MODE_REC &&
        !ui_record_parameter_has_pending_change(RECORD_SNAPSHOT_PARAMETER))
        ui_apply_record_mode_settings(ui_input_settings.record_mode, 1);
}
