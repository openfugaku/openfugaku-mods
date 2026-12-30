/* DRIVE through stock's own record calls, as stock's DRIVE menu applies it:
 * a plain row writes the DRIVE profile value, a mode-variant row (CH, CL)
 * applies its mode setting. Both complete before apply returns. A choice in
 * stock's own DRIVE menu is reported too, even one that keeps the value. */
#include "fm_stock_settings_exr2.h"
#include "fm_stock_action_facts.h"
#include "provider.h"
#include "api.h"
#include "fm_stock_settings_exr2_record_mode.h"

#include <string.h>

enum { DISALLOWED = 2 };
static const FM_SettingRevision revision = 1;

struct DriveChoice {
    uint32_t key, apply_key, mode_setting, mode_key, caption, list_setting;
    const char *name;
};

#if FM_STOCK_DRIVE_CHOICE_COUNT
static const struct DriveChoice drive[] = {FM_STOCK_DRIVE_CHOICES};
#define DRIVE_COUNT (sizeof drive / sizeof drive[0])

static struct {
    struct FM_SettingObserver observer;
    bool applying;
} state;

static const struct DriveChoice *choice_for(uint32_t key)
{
    for (size_t i = 0; i < DRIVE_COUNT; ++i)
        if (drive[i].key == key)
            return &drive[i];
    return NULL;
}

static bool allowed(const struct DriveChoice *choice)
{
    return choice->mode_setting ?
        ui_setting_availability((int)choice->mode_setting, choice->mode_key) < DISALLOWED :
        ui_setting_availability(FM_STOCK_DRIVE_SETTING, choice->apply_key) < DISALLOWED;
}

static uint32_t drive_current(void)
{
    const uint32_t key = (uint32_t)uicom_map_setting_code(FM_STOCK_DRIVE_SETTING,
        ui_setting_get_current_profile_value_forward(FM_STOCK_DRIVE_SETTING, 0), 1, 0);
    for (size_t i = 0; i < DRIVE_COUNT; ++i)
        if (drive[i].apply_key == key &&
            (!drive[i].mode_setting || ui_setting_current_value(drive[i].mode_setting) == drive[i].mode_key))
            return drive[i].key;
    return FM_STOCK_SETTINGS_EXR2_NO_KEY;
}

struct FM_SettingDescription FM_StockSettingsExr2_driveDescribe(void)
{
    struct FM_SettingDescription result = {0};
    for (size_t op = 0; op < FM_SETTING_OPERATION_COUNT; ++op)
        result.support[op] = FM_SETTING_UNSUPPORTED;
    result.support[FM_SETTING_READ] = FM_SETTING_SUPPORTED;
    result.support[FM_SETTING_CHOICES] = FM_SETTING_SUPPORTED;
    result.support[FM_SETTING_APPLY] = FM_SETTING_SUPPORTED;
    result.support[FM_SETTING_REPORT_CHANGES] = FM_SETTING_SUPPORTED;
    result.value_forms = FM_SETTING_VALUE_FORM(FM_SETTING_NAME);
    result.selected_read = true;
    result.change_coverage = FM_SETTING_MOD_APPLY | FM_SETTING_STOCK_USER;
    result.witness = FM_SETTING_WITNESS_STORED | FM_SETTING_WITNESS_SHOOTING;
    return result;
}

enum FM_SettingReadResult FM_StockSettingsExr2_driveRead(enum FM_SettingReadContext mode, struct FM_SettingRead *out)
{
    if (mode != FM_SETTING_UI_READ)
        return FM_SETTING_READ_DENIED;
    const uint32_t key = drive_current();
    *out = (struct FM_SettingRead){
        .revision = revision,
        .choice_count = DRIVE_COUNT,
        .has_selected = key != FM_STOCK_SETTINGS_EXR2_NO_KEY,
        .selected = key,
        .availability = {.requested_shown = true, .shown = true, .allowed = true},
    };
    return FM_SETTING_READ_OK;
}

enum FM_SettingReadResult FM_StockSettingsExr2_driveChoice(FM_SettingRevision at, size_t index,
    struct FM_SettingChoice *out)
{
    if (index >= DRIVE_COUNT)
        return FM_SETTING_READ_INVALID;
    if (at != revision)
        return FM_SETTING_READ_STALE;
    const struct DriveChoice *native = &drive[index];
    *out = (struct FM_SettingChoice){
        .key = native->key,
        .saved_name = native->name,
        .value = {FM_SETTING_NAME, {.name = native->name}},
        .availability = {.requested_shown = true, .shown = true, .allowed = allowed(native)},
        .presentation = {.caption = {.resource = native->caption}},
    };
    return FM_SETTING_READ_OK;
}

enum FM_SettingReason FM_StockSettingsExr2_driveApply(struct FM_SettingSelection selection, bool *committed)
{
    if (selection.revision != revision)
        return FM_SETTING_STALE_REVISION;
    const struct DriveChoice *value = choice_for(selection.key);
    if (!value)
        return FM_SETTING_INVALID_CHOICE;
    if (!allowed(value))
        return FM_SETTING_DISALLOWED;
    state.applying = true;
    if (value->mode_setting) {
        ui_apply_setting(value->mode_setting, value->mode_key);
    } else {
        ui_setting_set_current_profile_value_forward(FM_STOCK_DRIVE_SETTING,
            uicom_map_setting_code(FM_STOCK_DRIVE_SETTING, (int)value->apply_key, 0, 1), 0);
        FM_StockSettingsExr2_prepareRecordMode();
    }
    state.applying = false;
    *committed = drive_current() == selection.key;
    if (*committed && state.observer.changed) {
        const struct FM_SettingChange notice = {{FM_SETTING(Drive), FM_SETTING_LIVE, 0, 0},
            {FM_SETTING_NAME, {.name = value->name}}, FM_SETTING_MOD_APPLY, 0};
        state.observer.changed(state.observer.context, &notice);
    }
    return FM_SETTING_REASON_NONE;
}

void FM_StockSettingsExr2_driveObserve(const struct FM_SettingObserver *observer)
{
    state.observer = *observer;
}

void FM_StockSettingsExr2_driveApplied(unsigned int setting)
{
    size_t i = 0;
    if (state.applying || !state.observer.changed)
        return;
    while (i < DRIVE_COUNT && drive[i].list_setting != setting && drive[i].mode_setting != setting)
        ++i;
    if (setting != FM_STOCK_DRIVE_SETTING && i == DRIVE_COUNT)
        return;
    const uint32_t key = drive_current();
    const struct DriveChoice *current = choice_for(key);
    if (key == FM_STOCK_SETTINGS_EXR2_NO_KEY || !current)
        return;
    const struct FM_SettingChange notice = {{FM_SETTING(Drive), FM_SETTING_LIVE, 0, 0},
        {FM_SETTING_NAME, {.name = current->name}}, FM_SETTING_STOCK_USER, 0};
    state.observer.changed(state.observer.context, &notice);
}

#else
void FM_StockSettingsExr2_driveApplied(unsigned int setting)
{
    (void)setting;
}
#endif
