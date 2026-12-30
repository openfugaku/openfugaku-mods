#include "fm_stock_settings_exr2.h"
#include "fm_stock_action_facts.h"

/* The row adapter owns settings with service bindings. Only unbound LCD
 * levels and IMAGE QUALITY can leave a direct stock preview to restore. */
#define DIRECT_PREVIEW (!FM_STOCK_LEVEL_BRIGHTNESS_SETTING || !FM_STOCK_QUALITY_NAME_COUNT)

static enum FM_SettingId restoring;
#if DIRECT_PREVIEW
static unsigned int restore_setting;
#endif
#if FM_STOCK_QUALITY_NAME_COUNT || FM_STOCK_LEVEL_BRIGHTNESS_SETTING
static struct FM_StockSettings *cancel_service;
static FM_SettingPreview cancel_session;

bool FM_StockSettingsExr2_deferCancel(struct FM_StockSettings *service, FM_SettingPreview session,
    const struct FM_StockSettingsExr2PreviewPort *port)
{
    if (!service || !session || cancel_session || restoring != FM_Setting_None) return false;
    cancel_service = service;
    cancel_session = session;
    port->schedule(10);
    return true;
}
#endif

bool FM_StockSettingsExr2_actionReady(unsigned int setting)
{
    if (restoring != FM_Setting_None) return false;
#if FM_STOCK_QUALITY_NAME_COUNT || FM_STOCK_LEVEL_BRIGHTNESS_SETTING
    if (cancel_session) return false;
#endif
    return FM_StockSettingsExr2_liveReady(setting);
}

#if DIRECT_PREVIEW
static bool restore(enum FM_SettingId id, unsigned int setting)
{
    if (!FM_STOCK_QUALITY_NAME_COUNT && id == FM_Setting_ImageQuality)
        return FM_StockSettingsExr2_qualityPreview(setting, FM_STOCK_SETTINGS_EXR2_NO_KEY);
    return !FM_STOCK_LEVEL_BRIGHTNESS_SETTING &&
        FM_StockSettingsExr2_lcdPreview(setting, FM_STOCK_SETTINGS_EXR2_NO_KEY);
}
#endif

void FM_StockSettingsExr2_resumeRestore(const struct FM_StockSettingsExr2PreviewPort *port)
{
#if FM_STOCK_QUALITY_NAME_COUNT || FM_STOCK_LEVEL_BRIGHTNESS_SETTING
    if (cancel_session) {
        struct FM_SettingRequest request = FM_StockSettingsCancelPreview(cancel_service, cancel_session);
        if (request.admission != FM_SETTING_ACCEPTED) {
            port->schedule(10);
            return;
        }
        cancel_session = 0;
        cancel_service = 0;
        port->changed();
    }
#endif
#if DIRECT_PREVIEW
    if (restoring == FM_Setting_None)
        return;
    if (!restore(restoring, restore_setting)) {
        port->schedule(10);
        return;
    }
    restoring = FM_Setting_None;
    port->changed();
#endif
}

uint32_t FM_StockSettingsExr2_current(enum FM_SettingId id, uint32_t button, unsigned int setting)
{
    if (!FM_STOCK_LEVEL_BRIGHTNESS_SETTING && (id == FM_Setting_LcdBrightness || id == FM_Setting_LcdColor))
        return FM_StockSettingsExr2_lcdCurrent(setting);
#if !FM_STOCK_FN_BUTTON_COUNT
    if (id == FM_Setting_FnAssignment && button && button <= 256)
        return FM_StockSettingsExr2_fnCurrent(setting, button - 1);
#else
    (void)button;
#endif
    return FM_STOCK_SETTINGS_EXR2_NO_KEY;
}

bool FM_StockSettingsExr2_change(enum FM_SettingId id, uint32_t button, const struct FM_StockSettingsExr2Picker *picker,
    const struct FM_StockSettingsExr2PreviewPort *port, uint32_t key, bool commit)
{
#if FM_STOCK_FN_BUTTON_COUNT
    (void)button;
#endif
    const bool cancel = !commit && key == FM_STOCK_SETTINGS_EXR2_NO_KEY;
    if (restoring != FM_Setting_None)
        return cancel;
#if FM_STOCK_QUALITY_NAME_COUNT || FM_STOCK_LEVEL_BRIGHTNESS_SETTING
    if (cancel_session) return cancel;
#endif
    if (!cancel && !FM_StockSettingsExr2_liveReady(picker->setting))
        return false;
    switch (id) {
    case FM_Setting_FilmSimulation:
    case FM_Setting_WhiteBalance:
        return commit ? FM_StockSettingsExr2_liveApply(picker, port, key) :
            FM_StockSettingsExr2_livePreview(picker, port, key);
#if !FM_STOCK_LEVEL_BRIGHTNESS_SETTING
    case FM_Setting_LcdBrightness:
    case FM_Setting_LcdColor:
        if (cancel) break;
        return commit ? FM_StockSettingsExr2_lcdApply(picker->setting, key) :
            FM_StockSettingsExr2_lcdPreview(picker->setting, key);
#endif
#if !FM_STOCK_QUALITY_NAME_COUNT
    case FM_Setting_ImageQuality:
        if (cancel) break;
        return commit ? FM_StockSettingsExr2_qualityApply(picker->setting, key) :
            FM_StockSettingsExr2_qualityPreview(picker->setting, key);
#endif
#if !FM_STOCK_FN_BUTTON_COUNT
    case FM_Setting_FnAssignment:
        return commit && button && button <= 256 &&
            FM_StockSettingsExr2_fnApply(picker->setting, button - 1, key);
#endif
    default:
        return false;
    }
#if DIRECT_PREVIEW
    if (!restore(id, picker->setting)) {
        restoring = id;
        restore_setting = picker->setting;
        port->schedule(10);
    }
    return true;
#endif
}
