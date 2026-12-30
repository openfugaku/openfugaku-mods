/* ULTRAFINE and ULTRAFINE+RAW as IMAGE QUALITY choices of the stock-settings
 * service, so pickers that set quality through it offer and accept them. The
 * quality override (ultrafine.c) still owns processing and the saved value. */
#include "fm_event.h"
#include "fm_stock_settings.h"
#include "fm_stock_settings_ready.h"
#include "../../include/target/fm_ultrafine_port.h"

static const struct FM_SettingChoice choices[] = {
    {.key = FM_ULTRAFINE_KEY, .saved_name = "ultra_fine", .value = {FM_SETTING_NAME, {.name = "ultra_fine"}},
     .presentation = {.caption = {.utf8 = "ULTRAFINE"}}, .added = true,
     .extension = {FM_SETTING_EXTENSION_BESIDE_FIELD, FM_SETTING_EXTENSION_SAVED_NAME, "fine"}},
    {.key = FM_ULTRAFINE_RAW_KEY, .saved_name = "ultra_fine_raw", .value = {FM_SETTING_NAME, {.name = "ultra_fine_raw"}},
     .presentation = {.caption = {.utf8 = "ULTRAFINE+RAW"}}, .added = true,
     .extension = {FM_SETTING_EXTENSION_BESIDE_FIELD, FM_SETTING_EXTENSION_SAVED_NAME, "fine_raw"}},
};

static void enroll_choices(const struct FM_StockSettingsReady *ready)
{
    const struct FM_SettingRef ref = {.setting = FM_SETTING(ImageQuality), .instance = FM_SETTING_LIVE};
    unsigned int i;
    for (i = 0; i < sizeof choices / sizeof choices[0]; ++i)
        (void)FM_StockSettingsEnroll(ready->settings, ref, (FM_SettingOwner)choices, &choices[i]);
}
FM_ON(FM_StockSettingsReady, enroll_choices);
