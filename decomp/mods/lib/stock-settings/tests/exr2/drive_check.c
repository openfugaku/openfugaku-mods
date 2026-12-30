/* EXR II DRIVE: reads, choices, and applies through stock's record calls. */
#include "fm_stock_settings_exr2.h"
#include "provider.h"

#include <assert.h>
#include <string.h>

static int profile, mode, refused_key = -1, prepared;

int ui_setting_get_current_profile_value_forward(int setting, int index)
{
    assert(setting == 0x265 && !index);
    return profile;
}

void ui_setting_set_current_profile_value_forward(int setting, int value, int index)
{
    assert(setting == 0x265 && !index);
    profile = value;
}

/* Stock's profile code is the DRIVE key plus 0x100 in this check. */
int uicom_map_setting_code(unsigned int setting, int value, int from, int to)
{
    assert(setting == 0x265);
    return from == 1 && to == 0 ? value - 0x100 : value + 0x100;
}

/* Stock selects a command, decodes its mode and prepares that mode. */
int ui_select_record_action_with_setting_override(void) { return 7; }

int ui_record_mode_from_command(unsigned int command)
{
    assert(command == 7);
    return 3;
}

void ui_prepare_record_mode_settings(int record_mode)
{
    assert(record_mode == 3);
    ++prepared;
}

int ui_setting_availability(unsigned int setting, unsigned int value)
{
    (void)setting;
    return (int)value == refused_key ? 2 : 0;
}

unsigned int ui_setting_current_value(unsigned int setting)
{
    assert(setting == 0x272);
    return (unsigned int)mode;
}

void ui_apply_setting(unsigned int setting, unsigned int value)
{
    assert(setting == 0x272);
    mode = (int)value;
    profile = 0xf + 0x100;
}

static unsigned int changes;
static const char *changed_name;
static enum FM_SettingProvenance changed_by;

static void changed(void *unused, const struct FM_SettingChange *change)
{
    (void)unused;
    assert(change->ref.setting->id == FM_Setting_Drive);
    assert(change->value.form == FM_SETTING_NAME);
    changed_name = change->value.name;
    changed_by = change->provenance;
    ++changes;
}

static enum FM_SettingCompletion applied(struct FM_StockSettings *service, struct FM_SettingRef ref, uint32_t key)
{
    const struct FM_SettingRequest request = FM_StockSettingsApply(service, ref, (struct FM_SettingSelection){key, 1});
    assert(request.admission == FM_SETTING_ACCEPTED && request.token);
    struct FM_SettingOutcome outcome;
    assert(FM_StockSettingsOutcome(service, request.token, &outcome));
    return outcome.completion;
}

unsigned int FM_StockSettingsTest_status(void) { return 0x13; }
unsigned int dispatch_current_task(void) { return 1; }
unsigned char interface_core_index(void) { return 0; }
int ui_setting_get_current_profile_value(int setting, int image)
{ (void)setting; (void)image; assert(0); return 0; }
void ui_setting_set_current_profile_value(int setting, int value, int image)
{ (void)setting; (void)value; (void)image; assert(0); }

int main(void)
{
    struct FM_StockSettings *service = FM_StockSettingsBody();
    const struct FM_SettingRef drive = {FM_SETTING(Drive), FM_SETTING_LIVE, 0, 0};
    const struct FM_SettingObserver observer = {.changed = changed};
    assert(FM_StockSettingsObserve(service, &observer));

    profile = 0x100;
    struct FM_SettingRead read;
    assert(FM_StockSettingsRead(service, drive, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK);
    assert(read.choice_count == 3 && read.has_selected && read.selected == 0);
    assert(FM_StockSettingsRead(service, drive, FM_SETTING_STARTUP_READ, &read) == FM_SETTING_READ_DENIED);

    struct FM_SettingChoice choice;
    assert(FM_StockSettingsChoice(service, drive, 1, 2, &choice) == FM_SETTING_READ_OK);
    assert(choice.key == 0xf0001 && !strcmp(choice.saved_name, "983041") &&
        choice.presentation.caption.resource == 0x634 && choice.availability.allowed);

    assert(applied(service, drive, 5) == FM_SETTING_COMMITTED && profile == 0x105 && prepared == 1);
    assert(changes == 1 && changed_name && !strcmp(changed_name, "5") && changed_by == FM_SETTING_MOD_APPLY);
    /* Stock's DRIVE menu applies a row's list setting, even for the current choice. */
    FM_StockSettingsExr2_driveApplied(0x2f8);
    assert(changes == 2 && changed_name && !strcmp(changed_name, "5") && changed_by == FM_SETTING_STOCK_USER);
    FM_StockSettingsExr2_driveApplied(0x123);
    assert(changes == 2);
    assert(applied(service, drive, 0xf0001) == FM_SETTING_COMMITTED && mode == 1);
    assert(FM_StockSettingsRead(service, drive, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.selected == 0xf0001);

    refused_key = 0;
    assert(FM_StockSettingsApply(service, drive, (struct FM_SettingSelection){0, 1}).admission == FM_SETTING_REJECTED);
    assert(FM_StockSettingsApply(service, drive, (struct FM_SettingSelection){4, 1}).admission == FM_SETTING_REJECTED);
    assert(FM_StockSettingsApply(service, drive, (struct FM_SettingSelection){5, 2}).admission == FM_SETTING_REJECTED);
    assert(changes == 3);
    return 0;
}
