/* EXR II display adjustments as stock's live 11-step levels.
 * A preview steps the level on the display as stock's own slider does; an
 * apply, or the end of a preview, finishes at a level as stock's OK does. */
#include "fm_stock_settings_exr2.h"
#include "fm_stock_action_facts.h"
#include "api.h"

#define FM_STOCK_ACTION_LEVEL_MAXIMUM 10
/* The input snapshot stock's return to SCREEN SET-UP commits into. */
#define FM_STOCK_ACTION_INPUT_COMMIT_SNAPSHOT 0

static unsigned int FM_StockSettingsExr2_previewSetting;
static uint32_t FM_StockSettingsExr2_previewStart;
static int FM_StockSettingsExr2_previewing;

static int FM_StockSettingsExr2_lcdSlider(unsigned int setting)
{
#ifdef FM_STOCK_LEVEL_EVF_SETTING
    return setting == FM_STOCK_LEVEL_BRIGHTNESS_SETTING || setting == FM_STOCK_LEVEL_EVF_SETTING;
#else
    return setting == FM_STOCK_SETTING_LCD_BRIGHTNESS ||
        setting == FM_STOCK_SETTING_LCD_CHROMA;
#endif
}

/* A body whose checked facts name no level setting has no slider to step,
 * and its stock tables name none of the slider's routines. */
#if FM_STOCK_LEVEL_BRIGHTNESS_SETTING
static int FM_StockSettingsExr2_lcdStep(unsigned int setting, uint32_t key)
{
    /* Refused while a record parameter change is pending: the gate stock's
     * own key handlers use (0x009050d0). */
    if (!FM_StockSettingsExr2_lcdSlider(setting) || key > FM_STOCK_ACTION_LEVEL_MAXIMUM ||
        ui_record_parameter_has_pending_change(0) != 0)
        return 0;
    ui_frame_set_field_113c8((int)setting);
    ui_apply_selected_display_adjustment(key);
    return 1;
}

/* Stock's OK saves the active image (ui_setting_flags_backup, from machine
 * 28's action 92) and its return to SCREEN SET-UP commits it into the backup. */
static int FM_StockSettingsExr2_lcdFinish(unsigned int setting, uint32_t key)
{
    if (!FM_StockSettingsExr2_lcdStep(setting, key)) return 0;
    ui_setting_flags_backup();
    ui_input_swap_state(FM_STOCK_ACTION_INPUT_COMMIT_SNAPSHOT);
    return 1;
}
#else
static int FM_StockSettingsExr2_lcdStep(unsigned int setting, uint32_t key)
{ (void)setting; (void)key; return 0; }
static int FM_StockSettingsExr2_lcdFinish(unsigned int setting, uint32_t key)
{ (void)setting; (void)key; return 0; }
#endif

uint32_t FM_StockSettingsExr2_lcdCurrent(unsigned int setting)
{
    if (!FM_StockSettingsExr2_lcdSlider(setting)) return FM_STOCK_SETTINGS_EXR2_NO_KEY;
    return (uint32_t)ui_setting_get_current_profile_value_forward((int)setting, 0);
}

bool FM_StockSettingsExr2_lcdPreview(unsigned int setting, uint32_t key)
{
    if (key == FM_STOCK_SETTINGS_EXR2_NO_KEY) {
        if (!FM_StockSettingsExr2_previewing || setting != FM_StockSettingsExr2_previewSetting)
            return true;
        if (!FM_StockSettingsExr2_lcdFinish(setting, FM_StockSettingsExr2_previewStart))
            return false;
        FM_StockSettingsExr2_previewing = 0;
        return true;
    }
    if (!FM_StockSettingsExr2_previewing ||
        FM_StockSettingsExr2_previewSetting != setting) {
        uint32_t start = FM_StockSettingsExr2_lcdCurrent(setting);
        if (!FM_StockSettingsExr2_lcdStep(setting, key)) return false;
        FM_StockSettingsExr2_previewStart = start;
        FM_StockSettingsExr2_previewSetting = setting;
        FM_StockSettingsExr2_previewing = 1;
        return true;
    }
    if (!FM_StockSettingsExr2_lcdStep(setting, key)) return false;
    return true;
}

bool FM_StockSettingsExr2_lcdApply(unsigned int setting, uint32_t key)
{
    if (!FM_StockSettingsExr2_lcdFinish(setting, key)) return false;
    FM_StockSettingsExr2_previewing = 0;
    return true;
}
