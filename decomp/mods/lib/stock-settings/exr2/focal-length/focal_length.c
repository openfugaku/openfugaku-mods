/* The digital teleconverter's step on the X70 (UI_SETP_SUPER_RESOLUTION_ZOOM_STEP).
 *
 * Stock saves the step in the profile tail (0x1638..0x170b of each profile image), which
 * ui_backup_load_three_images resets from its defaults at every boot. */
#include <stdint.h>
#include "../../include/fm_stock_focal_length.h"
#include "api.h"
#include "fm_hook.h"
#include "fm_camera_state.h"
#include "fm_event.h"
#include "ui/record/ui_input_settings.h"

/* 0 native 28mm, 1 35mm, 2 50mm. */
#define FOCAL_LENGTH_SETTING 0x14u

extern unsigned short ui_current_operation_status[];
#define CREC 70

static const struct FM_StockFocalLengthKeeper *keeper;
void FM_StockFocalLength_setKeeper(const struct FM_StockFocalLengthKeeper *owner) { keeper = owner; }
static bool keeps(void) { return keeper && keeper->keeps(); }

int FM_StockFocalLength_saved(void)
{
    int step = uicom_map_setting_code(FOCAL_LENGTH_SETTING,
        ui_setting_get_current_profile_value(FOCAL_LENGTH_SETTING, 0), 1, 3);
    return step >= 0 && step <= 2 ? step : -1;
}

int FM_StockFocalLength_applied(void)
{
    int step = ui_input_settings.super_resolution_zoom_step;
    return ui_input_settings.super_resolution_zoom == (step != 0) ? step : -1;
}

bool FM_StockFocalLength_available(void) { return ui_super_resolution_zoom_is_available() != 0; }

bool FM_StockFocalLength_allows(unsigned int step)
{
    return step < FM_STOCK_FOCAL_LENGTH_STEPS && FM_StockFocalLength_available() &&
        (!step || setting_value_is_available(ui_input_settings.record_mode, FOCAL_LENGTH_SETTING, step));
}

bool FM_StockFocalLength_shootingIdle(void)
{
    unsigned int status = *(volatile unsigned short *)&ui_current_operation_status[CREC];
    return FM_CameraState_recIdle() && FM_CameraState_mode() == FM_CAMERA_STATE_REC &&
        (status == 4 || status == 5);
}

static void mode_changed(void) { if (keeper) keeper->mode_changed(); }
FM_ON(FM_CameraStateChanged, mode_changed);

/* Stock reconciliation clears the applied focal length while the
 * teleconverter is unavailable. In RAW, burst and some ISO and DYNAMIC
 * RANGE states it also saves OFF, so the choice is lost. Leave the saved
 * choice in place; only this unavailable-zoom branch reaches the call. */
void focal_length_keep_saved_choice(int setting, int value, int index)
{
    if (!keeps())
        ui_setting_set_current_profile_value_forward(setting, value, index);
}
FM_HOOK_CALL(ui_reconcile_record_setting_availability, ui_setting_set_current_profile_value_forward,
              1, focal_length_keep_saved_choice);

/* Reassert the remembered choice even after stock restores the profile tail
 * or reapplies a stale profile value. The profile is an application target,
 * not the authority for a choice already loaded from SETTINGS.JSN. */
int focal_length_restore_saved_choice(void)
{
    int available = ui_super_resolution_zoom_is_available();
    int saved;
    if (!keeps()) return available;
    keeper->restore();
    if (!available) return available;
    saved = FM_StockFocalLength_saved();
    if (saved >= 0 && saved <= 2 &&
        setting_value_is_available(ui_input_settings.record_mode, FOCAL_LENGTH_SETTING, saved)) {
        if (ui_input_settings.super_resolution_zoom_step != saved)
            ui_input_set_super_resolution_zoom_step(saved);
        if (ui_input_settings.super_resolution_zoom != (saved != 0))
            ui_input_set_super_resolution_zoom(saved != 0);
    }
    return available;
}
FM_HOOK_CALL(ui_reconcile_record_setting_availability, ui_super_resolution_zoom_is_available,
              1, focal_length_restore_saved_choice);

/* Leaving burst through the DRIVE menu, stock saves the applied focal length.
 * Burst has already cleared it, so that save would record 28mm. Save only an
 * applied choice; the reconciliation above restores the saved one. */
void focal_length_save_applied_choice(int setting, int value, int index)
{
    if (keeps() &&
        !ui_input_settings.super_resolution_zoom_step) return;
    ui_setting_set_current_profile_value_forward(setting, value, index);
}
FM_HOOK_CALL(ui_handle_option_action, ui_setting_set_current_profile_value_forward,
              2, focal_length_save_applied_choice);

static int user_write;

/* Stock profile writes also occur during restore/reconciliation. Only a
 * marked selection or the explicit SHOOTING MENU reset is the user's choice. */
void focal_length_profile_written(int setting, int value, int index)
{
    ui_setting_set_current_profile_value(setting, value, index);
    if (!keeps() || (unsigned int)setting != FOCAL_LENGTH_SETTING || index || !user_write) return;
    int step = FM_StockFocalLength_saved();
    if (step >= 0) keeper->chosen(step);
}
FM_HOOK_CALL(ui_setting_set_current_profile_value_forward, ui_setting_set_current_profile_value,
              1, focal_length_profile_written);

/* User selections: ui_apply_setting's DIGITAL TELE-CONV. case (menu, Q, Fn
 * pickers, bindings) and the control-ring step. */
void focal_length_user_choice(int setting, int value, int index)
{
    user_write = 1;
    ui_setting_set_current_profile_value_forward(setting, value, index);
    user_write = 0;
}
FM_HOOK_CALL(ui_apply_setting, ui_setting_set_current_profile_value_forward, 98, focal_length_user_choice);
FM_HOOK_CALL(ui_apply_record_focus_tracking_mode, ui_setting_set_current_profile_value_forward, 1,
              focal_length_user_choice);
/* The reset's setting 0x14 call only; other stock profile/default restores
 * must not replace the remembered choice. */
FM_HOOK_CALL(ui_reset_record_setting_values, ui_setting_set_current_profile_value_forward, 107,
              focal_length_user_choice);
