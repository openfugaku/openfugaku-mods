#include "provider.h"
#include "fm_stock_settings_exr2.h"
#include "ui/record/ui_input_settings.h"
#include <assert.h>
#include <string.h>

struct test_input_settings ui_input_settings;
static int stored[1024], effective_photometry, photometry_row_status, photometry_multi_status, photometry_raw_status, photometry_query = 3, effective_wb, effective_iso = 29, iso_row_status;
static int effective_guide = 0, effective_drive = 19;
static unsigned int task = 1, guide_writes, guide_queries;
static int guide_status[4], ignore_guide;
int ui_read_available_iso_profile_code(int mode) { (void)mode; return effective_iso; }
unsigned int FM_StockSettingsTest_status(void) { return 0x13; }
unsigned int dispatch_current_task(void) { return task; }
unsigned char interface_core_index(void) { return 0; }
unsigned int FM_StockSettingsExr2_lcdCurrent(unsigned int setting) { (void)setting; return 0; }
int ui_setting_availability(unsigned int setting, unsigned int key)
{
    if (setting == 230) {
        assert(key < 4);
        ++guide_queries;
        return guide_status[key];
    }
    return setting == 123 && key == 31 ? iso_row_status : setting == 616 ? 0 :
    setting == 140 && key == (unsigned int)photometry_query ? photometry_row_status :
    setting == 140 && key == 0 ? photometry_multi_status :
    setting == 140 && key == 4 ? photometry_raw_status : 0; }
int ui_setting_get_current_profile_value(int setting, int index)
{ assert(index == 0); return stored[setting]; }
void ui_setting_set_current_profile_value(int setting, int value, int index)
{ assert(index == 0); stored[setting] = value; }
unsigned int ui_setting_current_value(unsigned int setting)
{ assert(setting == 50 || setting == 140 || setting == 230 || setting == 616);
  return (unsigned int)(setting == 140 ? effective_photometry : setting == 230 ? effective_guide :
      setting == 616 ? effective_drive : effective_wb); }
void ui_apply_setting(unsigned int setting, unsigned int key)
{
    if (setting == 140) { stored[setting] = (int)key; effective_photometry = (int)key; return; }
    if (setting == 123) { effective_iso = (int)key; return; }
    if (setting == 230) {
        ++guide_writes;
        if (!ignore_guide) stored[setting] = effective_guide = (int)key;
        return;
    }
    if (setting == 275) { stored[setting] = (int)key; return; }
    if (setting >= 54 && setting <= 56) { stored[setting] = (int)key; return; }
    if (setting == 624) { stored[setting] = (int)key; effective_drive = 6; return; }
    assert(setting == 50); stored[setting] = (int)key; effective_wb = (int)key;
}
int uicom_map_setting_code(unsigned int setting, int value, int from, int to)
{
    if (setting == 50 && from == 1 && to == 3) {
        static const int inputs[] = {0, 8, 9, 10, 1, 2, 3, 4, 5, 6, 7};
        return value >= 0 && value < 11 ? inputs[value] : -1;
    }
    if (setting >= 120 && setting <= 122) {
        if (from == 0 && to == 1) return value >= 28 ? value - 27 : value >= 6 ? value + 3 : value;
        if (from == 1 && to == 0) return value >= 9 ? value - 3 : value >= 1 && value <= 3 ? value + 27 : value;
    }
    if (setting >= 209 && setting <= 217) {
        if (from == 0 && to == 1) return value == 0 ? 4 : value - 1;
        if (from == 1 && to == 0) return value == 4 ? 0 : value + 1;
    }
    assert((from == 0 && to == 1) || (from == 1 && to == 0));
    return value;
}

static struct FM_SettingSelection number(struct FM_StockSettings *service, struct FM_SettingRef ref,
    struct FM_SettingValue value)
{
    struct FM_SettingRead read;
    struct FM_SettingSelection selection;
    assert(FM_StockSettingsRead(service, ref, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK);
    assert(FM_StockSettingsFindValue(service, ref, read.revision, value, FM_SETTING_EXACT, &selection));
    return selection;
}
static void restore(struct FM_StockSettings *service, struct FM_SettingRef ref, struct FM_SettingSelection selection)
{
    struct FM_SettingOutcome outcome;
    struct FM_SettingRequest request = FM_StockSettingsRestorePreference(service, ref, selection);
    assert(request.admission == FM_SETTING_ACCEPTED && FM_StockSettingsOutcome(service, request.token, &outcome) &&
        outcome.completion == FM_SETTING_COMMITTED);
}
static void fixed_guides(struct FM_StockSettings *service)
{
    enum FM_FramingGuide guide;
    task = 2;
    assert(!FM_StockSettingsReadGuide(service, &guide));
    assert(!FM_StockSettingsCommitGuide(service, FM_GUIDE_GRID_24));
    task = 1;
    effective_guide = 2; /* No row for this key. */
    assert(!FM_StockSettingsReadGuide(service, &guide));
    effective_guide = 0;
    assert(FM_StockSettingsReadGuide(service, &guide) && guide == FM_GUIDE_GRID_9);
    assert(!guide_queries);
    assert(!FM_StockSettingsCommitGuide(service, (enum FM_FramingGuide)3));
    guide_status[0] = 2;
    assert(!FM_StockSettingsCommitGuide(service, FM_GUIDE_GRID_24));
    guide_status[0] = 0;
    guide_status[3] = 3;
    assert(!FM_StockSettingsCommitGuide(service, FM_GUIDE_GRID_24));
    guide_status[3] = 1;
    service->preview = 1;
    assert(!FM_StockSettingsCommitGuide(service, FM_GUIDE_GRID_24));
    service->preview = 0;
    assert(!guide_writes);
    ignore_guide = 1;
    assert(!FM_StockSettingsCommitGuide(service, FM_GUIDE_GRID_24) && guide_writes == 1);
    ignore_guide = 0;
    assert(FM_StockSettingsCommitGuide(service, FM_GUIDE_GRID_24) && effective_guide == 3);
    assert(FM_StockSettingsReadGuide(service, &guide) && guide == FM_GUIDE_GRID_24);
    assert(FM_StockSettingsCommitGuide(service, FM_GUIDE_HD_FRAMING) && effective_guide == 1);
    assert(FM_StockSettingsReadGuide(service, &guide) && guide == FM_GUIDE_HD_FRAMING);
    assert(FM_StockSettingsCommitGuide(service, FM_GUIDE_GRID_9) && effective_guide == 0);
    guide_status[3] = 0;
}

int main(void)
{
    struct FM_StockSettings *service = FM_StockSettingsBody();
    struct FM_SettingRef wb = {FM_SETTING(WhiteBalance), FM_SETTING_LIVE, 0, 0};
    struct FM_SettingRead read;
    effective_wb = 4;
    assert(FM_StockSettingsRead(service, wb, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.has_selected && read.selected == 0 && read.has_effective && !strcmp(read.effective.name, "daylight") &&
        read.has_effective_key && read.effective_key == 4);
    struct FM_SettingSelection selection;
    assert(FM_StockSettingsFindName(service, wb, read.revision, "daylight", &selection) && selection.key == 4);
    assert(FM_StockSettingsApply(service, wb, selection).admission == FM_SETTING_ACCEPTED && stored[50] == 4);
    fixed_guides(service);
    struct FM_SettingRef guide = {FM_SETTING(FramingGuideline), FM_SETTING_LIVE, 0, 0};
    assert(FM_StockSettingsRead(service, guide, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.choice_count == 3 && read.has_selected && read.selected == 0 && read.availability.allowed);
    assert(FM_StockSettingsFindName(service, guide, read.revision, "grid9", &selection) && selection.key == 0);
    assert(FM_StockSettingsFindName(service, guide, read.revision, "grid24", &selection) && selection.key == 3);
    assert(FM_StockSettingsFindName(service, guide, read.revision, "hd_framing", &selection) && selection.key == 1);
    selection = (struct FM_SettingSelection){3, read.revision};
    assert(FM_StockSettingsApply(service, guide, selection).admission == FM_SETTING_ACCEPTED &&
        stored[230] == 3 && effective_guide == 3);
    assert(FM_StockSettingsRead(service, guide, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.has_selected && read.selected == 3);
    struct FM_SettingRef advanced = {FM_SETTING(AdvancedMode), FM_SETTING_LIVE, 0, 0};
    assert(FM_StockSettingsRead(service, advanced, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.choice_count == 2 && read.has_selected && read.selected == 0);
    assert(FM_StockSettingsFindName(service, advanced, read.revision, "multiple_exposure", &selection) &&
        selection.key == 1);
    assert(FM_StockSettingsApply(service, advanced, selection).admission == FM_SETTING_ACCEPTED &&
        stored[275] == 1);
    assert(FM_StockSettingsRead(service, advanced, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.has_selected && read.selected == 1);
    effective_drive = 6;
    struct FM_SettingRef bracket = {FM_SETTING(FilmSimulationBracket), FM_SETTING_LIVE, 0, 0};
    assert(FM_StockSettingsRead(service, bracket, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.choice_count == 1 && read.has_selected && read.selected == 0);
    assert(FM_StockSettingsFindName(service, bracket, read.revision, "on", &selection) && selection.key == 0);
    assert(FM_StockSettingsApply(service, bracket, selection).admission == FM_SETTING_ACCEPTED);
    struct FM_SettingRef photometry = {FM_SETTING(Photometry), FM_SETTING_LIVE, 0, 0};
    effective_photometry = 2;
    assert(FM_StockSettingsRead(service, photometry, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.has_selected && read.selected == 0 && read.has_effective && !strcmp(read.effective.name, "average") &&
        read.has_effective_key && read.effective_key == 2 && read.choice_count == 3);
    for (unsigned int key = 0; key < 3; ++key) {
        const char *names[] = {"multi", "spot", "average"};
        assert(FM_StockSettingsFindName(service, photometry, read.revision, names[key], &selection));
        assert(selection.key == key);
        assert(FM_StockSettingsApply(service, photometry, selection).admission == FM_SETTING_ACCEPTED);
        assert(stored[140] == (int)key && effective_photometry == (int)key);
    }
    assert(!FM_StockSettingsFindName(service, photometry, read.revision, "highlight", &selection));
    photometry_row_status = 2;
    assert(FM_StockSettingsFindName(service, photometry, read.revision, "multi", &selection));
    assert(FM_StockSettingsApply(service, photometry, selection).reason == FM_SETTING_DISALLOWED);
    photometry_row_status = 0;
    effective_photometry = 3;
    stored[140] = 4;
    assert(FM_StockSettingsRead(service, photometry, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        !read.has_selected && !read.has_effective && read.has_effective_key && read.effective_key == 3);
    assert(FM_StockSettingsRead(service, photometry, FM_SETTING_PUBLISHED_READ, &read) == FM_SETTING_READ_DENIED);
    struct FM_SettingDescription pd = FM_StockSettingsDescribe(service, FM_SETTING(Photometry));
    assert(pd.selected_read && pd.effective_read && pd.support[FM_SETTING_EXTEND] == FM_SETTING_SUPPORTED);
    assert(pd.support[FM_SETTING_RESTORE_PREFERENCE] == FM_SETTING_UNSUPPORTED);
    static const struct FM_SettingChoice highlights[] = {
        {.key = 3, .saved_name = "highlight", .value = {FM_SETTING_NAME, {.name = "highlight"}}, .added = true,
         .extension = {FM_SETTING_EXTENSION_IN_FIELD, FM_SETTING_EXTENSION_SAVED_NAME, "multi"}},
        {.key = 4, .saved_name = "raw_highlight", .value = {FM_SETTING_NAME, {.name = "raw_highlight"}}, .added = true,
         .extension = {FM_SETTING_EXTENSION_IN_FIELD, FM_SETTING_EXTENSION_SAVED_NAME, "multi"}},
    };
    assert(FM_StockSettingsEnroll(service, photometry, (FM_SettingOwner)highlights, &highlights[0]) ==
        FM_SETTING_REASON_NONE);
    photometry_row_status = 2;
    assert(FM_StockSettingsRead(service, photometry, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.choice_count == 4 && !read.availability.allowed);
    photometry_row_status = 0;
    assert(FM_StockSettingsEnroll(service, photometry, (FM_SettingOwner)highlights, &highlights[1]) ==
        FM_SETTING_REASON_NONE);
    photometry_query = 5;
    assert(FM_StockSettingsRead(service, photometry, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.has_selected && read.selected == 4 && read.has_effective && !strcmp(read.effective.name, "highlight") &&
        read.choice_count == 5);
    assert(FM_StockSettingsFindName(service, photometry, read.revision, "raw_highlight", &selection));
    assert(FM_StockSettingsApply(service, photometry, selection).admission == FM_SETTING_ACCEPTED &&
        stored[140] == 4 && effective_photometry == 4);
    photometry_multi_status = 2;
    assert(FM_StockSettingsApply(service, photometry, selection).reason == FM_SETTING_DISALLOWED);
    photometry_multi_status = 0;
    photometry_raw_status = 3;
    assert(FM_StockSettingsApply(service, photometry, selection).reason == FM_SETTING_DISALLOWED);
    photometry_raw_status = 0;
    struct FM_SettingRuleRequest hide = {.rule = FM_SETTING_HIDE, .owner = (FM_SettingOwner)highlights,
        .choice_only = true, .selection = selection, .active = true};
    assert(FM_StockSettingsRule(service, photometry, &hide) == FM_SETTING_REASON_NONE);
    struct FM_SettingChoice hidden;
    assert(FM_StockSettingsChoice(service, photometry, read.revision, 4, &hidden) == FM_SETTING_READ_OK &&
        !hidden.availability.shown && !hidden.availability.allowed);
    assert(FM_StockSettingsApply(service, photometry, selection).reason == FM_SETTING_DISALLOWED);
    hide.active = false;
    assert(FM_StockSettingsRule(service, photometry, &hide) == FM_SETTING_REASON_NONE);
    struct FM_SettingRef red = {FM_SETTING(WhiteBalanceRed), FM_SETTING_LIVE, 0, 0};
    selection = number(service, red, (struct FM_SettingValue){FM_SETTING_WB_RED_SHIFT, {.number = -2}});
    restore(service, red, selection);
    assert(stored[111] == 11 && stored[110] == 0 && stored[131] == 0);
    struct FM_SettingRef iso = FM_StockSettingsRecordModeBankRef(FM_SETTING(Iso), FM_SETTING_RECORD_BANK_PANORAMA);
    assert(FM_StockSettingsRead(service, iso, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK);
    assert(FM_StockSettingsFindName(service, iso, read.revision, "auto2", &selection));
    restore(service, iso, selection);
    assert(stored[122] == 2 && stored[120] == 0);
    struct FM_SettingRef live_iso = {FM_SETTING(Iso), FM_SETTING_LIVE, 0, 0};
    stored[120] = 11;
    assert(FM_StockSettingsRead(service, live_iso, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.has_selected && read.selected == 8 && read.has_effective_key && read.effective_key == 29);
    assert(FM_StockSettingsFindName(service, live_iso, read.revision, "auto", &selection) && selection.key == 0);
    assert(FM_StockSettingsApply(service, live_iso, selection).admission == FM_SETTING_ACCEPTED && effective_iso == 0);
    iso_row_status = 2;
    assert(FM_StockSettingsApply(service, live_iso, selection).reason == FM_SETTING_DISALLOWED);
    struct FM_SettingRef maximum = FM_StockSettingsIsoAutoBankRef(FM_SETTING(IsoAutoMaximum),
        FM_SETTING_ISO_AUTO3, FM_SETTING_RECORD_BANK_MULTIPLE_EXPOSURE);
    selection = number(service, maximum, (struct FM_SettingValue){FM_SETTING_SENSITIVITY, {.number = 800}});
    restore(service, maximum, selection);
    assert(stored[214] == 2 && stored[211] == 0);

    struct FM_SettingRef kelvin = {FM_SETTING(WhiteBalanceTemperature), FM_SETTING_LIVE, 0, 0};
    selection = number(service, kelvin, (struct FM_SettingValue){FM_SETTING_KELVIN, {.number = 6300}});
    assert(selection.key == 6);
    restore(service, kelvin, selection);
    assert(stored[51] == 6 && stored[50] == 4);
    struct FM_SettingRef sharpness = {FM_SETTING(Sharpness), FM_SETTING_LIVE, 0, 0};
    selection = number(service, sharpness, (struct FM_SettingValue){FM_SETTING_STEP_TENTHS, {.number = -20}});
    assert(selection.key == 4);
    restore(service, sharpness, selection);
    assert(stored[52] == 4);
    struct FM_SettingRef nr = {FM_SETTING(NoiseReduction), FM_SETTING_LIVE, 0, 0};
    selection = number(service, nr, (struct FM_SettingValue){FM_SETTING_NOISE_REDUCTION_STEPS, {.number = 2}});
    assert(selection.key == 4);
    restore(service, nr, selection);
    assert(stored[53] == 4 && stored[52] == 4);
    struct FM_SettingRef color = {FM_SETTING(Color), FM_SETTING_LIVE, 0, 0};
    assert(FM_StockSettingsDescribe(service, FM_SETTING(Color)).support[FM_SETTING_APPLY] == FM_SETTING_SUPPORTED);
    selection = number(service, color, (struct FM_SettingValue){FM_SETTING_STEP_TENTHS, {.number = -10}});
    assert(selection.key == 3);
    restore(service, color, selection);
    assert(stored[56] == 3 && stored[54] == 0 && stored[55] == 0);
    stored[56] = 2;
    selection = number(service, color, (struct FM_SettingValue){FM_SETTING_STEP_TENTHS, {.number = -10}});
    assert(FM_StockSettingsApply(service, color, selection).admission == FM_SETTING_ACCEPTED && stored[56] == 3);

    /* A live D RANGE selection names the record mode's bank it was read in. */
    struct FM_SettingRef dr_live = {FM_SETTING(DynamicRange), FM_SETTING_LIVE, 0, 0};
    struct FM_SettingRef dr_multi = FM_StockSettingsRecordModeBankRef(FM_SETTING(DynamicRange),
        FM_SETTING_RECORD_BANK_MULTIPLE_EXPOSURE);
    ui_input_settings.record_mode = 0;
    assert(FM_StockSettingsRead(service, dr_live, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        FM_StockSettingsFindName(service, dr_live, read.revision, "dr400", &selection));
    ui_input_settings.record_mode = 31;
    assert(FM_StockSettingsRestorePreference(service, dr_live, selection).reason == FM_SETTING_STALE_REVISION);
    ui_input_settings.record_mode = 0;
    assert(FM_StockSettingsRead(service, dr_multi, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        FM_StockSettingsFindName(service, dr_multi, read.revision, "dr200", &selection));
    restore(service, dr_multi, selection);
    assert(stored[101] == 2 && stored[100] == 0);

    assert(FM_StockSettingsRead(service, iso, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK);
    assert(!FM_StockSettingsFindValue(service, iso, read.revision,
        (struct FM_SettingValue){FM_SETTING_SENSITIVITY, {.number = 64}}, FM_SETTING_EXACT, &selection));
    selection = number(service, iso, (struct FM_SettingValue){FM_SETTING_SENSITIVITY, {.number = 200}});
    assert(selection.key == 8);
    restore(service, iso, selection);
    assert(FM_StockSettingsRead(service, iso, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.has_selected && read.selected == 8);
    struct FM_SettingRef base = FM_StockSettingsIsoAutoBankRef(FM_SETTING(IsoAutoBase), FM_SETTING_ISO_AUTO2,
        FM_SETTING_RECORD_BANK_PANORAMA);
    selection = number(service, base, (struct FM_SettingValue){FM_SETTING_SENSITIVITY, {.number = 100}});
    assert(selection.key == 16);
    restore(service, base, selection);
    assert(stored[207] == 16 && stored[201] == 0);
    struct FM_SettingRef shutter = FM_StockSettingsIsoAutoBankRef(FM_SETTING(IsoAutoMinimumShutter),
        FM_SETTING_ISO_AUTO3, FM_SETTING_RECORD_BANK_MULTIPLE_EXPOSURE);
    selection = number(service, shutter, (struct FM_SettingValue){FM_SETTING_SHUTTER_SECONDS, {.fraction = {1, 125}}});
    assert(selection.key == 6);
    restore(service, shutter, selection);
    assert(stored[223] == 6 && stored[207] == 16);
    return 0;
}

int ui_setting_get_current_profile_value_forward(int setting, int index)
{ (void)setting; (void)index; return 0; }
void ui_setting_set_current_profile_value_forward(int setting, int value, int index)
{ (void)setting; (void)value; (void)index; }
