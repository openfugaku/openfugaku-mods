/* The EXR II service against provider-fixture's body, with stock stand-ins. */
#include "provider.h"
#include "fm_stock_settings_exr2.h"
#include "fm_stock_settings_ready.h"
#include <assert.h>
#include <string.h>

enum { BRIGHTNESS = 101, COLOR = 102, QUALITY = 103, TELE = 104, INTERVAL = 119, SIZE = 120, ASPECT = 121,
    LOCK = 122, PROFILE_DATE = 151, PROFILE_STATUS = 152 };
static struct Native {
    uint32_t brightness, color, quality, tele, tele_effective;
    int availability[31];
    unsigned int reads, checks;
    bool tele_ignore;
    uint32_t interval_count, size, aspect, lock;
    uint32_t profile[2];
    bool profile_ignore;
} native;
static unsigned int task = 1, core, status = 0x53;
static int pending;
static int tele_available = 1, tele_publications, tele_live_reads, tele_availability_checks;
static void on_ui(bool ui) { task = ui ? 1 : 2; }

/* A mod's added IMAGE QUALITY choices. */
static const struct FM_SettingChoice declared[] = {
    {.key = 6, .saved_name = "ultra_fine", .value = {FM_SETTING_NAME, {.name = "ultra_fine"}},
     .presentation = {.caption = {.utf8 = "ULTRAFINE"}}, .added = true,
     .extension = {FM_SETTING_EXTENSION_BESIDE_FIELD, FM_SETTING_EXTENSION_SAVED_NAME, "fine"}},
    {.key = 7, .saved_name = "ultra_fine_raw", .value = {FM_SETTING_NAME, {.name = "ultra_fine_raw"}},
     .presentation = {.caption = {.utf8 = "ULTRAFINE+RAW"}}, .added = true,
     .extension = {FM_SETTING_EXTENSION_BESIDE_FIELD, FM_SETTING_EXTENSION_SAVED_NAME, "fine_raw"}},
};
static struct FM_StockSettings *ready_service;
static unsigned int ready_count;
void FM_StockSettingsReady_emit(const struct FM_StockSettingsReady *ready)
{
    ready_service = ready->settings;
    ++ready_count;
}

unsigned int dispatch_current_task(void) { return task; }
unsigned char interface_core_index(void) { return (unsigned char)core; }
unsigned int FM_StockSettingsTest_status(void) { return status; }
int ui_setting_get_current_profile_value_forward(int setting, int index)
{
    assert(index == 0);
    if (setting == PROFILE_DATE || setting == PROFILE_STATUS) return (int)native.profile[setting == PROFILE_STATUS];
    assert(setting == BRIGHTNESS || setting == COLOR);
    ++native.reads;
    return (int)(setting == BRIGHTNESS ? native.brightness : native.color);
}
void ui_setting_set_current_profile_value_forward(int setting, int value, int index)
{
    assert(setting == PROFILE_DATE && index == 0);
    if (!native.profile_ignore) native.profile[0] = (uint32_t)value;
}
unsigned int ui_setting_current_value(unsigned int setting)
{
    switch (setting) {
    case TELE: ++tele_live_reads; return 20 + native.tele_effective;
    case QUALITY: return native.quality;
    case SIZE: return native.size;
    case ASPECT: return native.aspect;
    case LOCK: return native.lock;
    default: assert(0); return 0;
    }
}
int ui_setting_get_current_profile_value(int setting, int image)
{
    assert(image == 0 && (setting == TELE || setting == INTERVAL));
    return setting == TELE ? 10 + (int)native.tele : (int)native.interval_count;
}
void ui_setting_set_current_profile_value(int setting, int value, int image)
{
    assert(image == 0);
    if (setting == INTERVAL) { native.interval_count = (uint32_t)value; return; }
    assert(setting == TELE && value >= 10 && value <= 12);
    native.tele = (uint32_t)(value - 10);
}
int uicom_map_setting_code(unsigned int setting, int value, int from, int to)
{
    assert(setting == TELE);
    if (from == 1 && to == 3) return value - 10;
    if (from == 0 && to == 3) return value - 20;
    if (from == 3 && to == 0) return value + 20;
    if (from == 3 && to == 1) return value + 10;
    assert(0); return -1;
}
int ui_super_resolution_zoom_is_available(void) { ++tele_availability_checks; return tele_available; }
int ui_apply_record_params_after_avout(void) { ++tele_publications; return 0; }
int ui_setting_availability(unsigned int setting, unsigned int key)
{
    if (setting == TELE && key >= 20 && key <= 22) key -= 20;
    assert(setting == BRIGHTNESS || setting == COLOR || setting == QUALITY || setting == TELE ||
        setting == INTERVAL || setting == SIZE || setting == ASPECT || setting == LOCK);
    assert(key < 31);
    ++native.checks;
    return native.availability[key];
}
int ui_record_parameter_has_pending_change(int parameter) { (void)parameter; return pending; }
void ui_apply_setting(unsigned int setting, unsigned int key)
{
    switch (setting) {
    case TELE: assert(key >= 20 && key <= 22); if (!native.tele_ignore) native.tele = key - 20; return;
    case QUALITY: native.quality = key; return;
    case INTERVAL: native.interval_count = key; return;
    case SIZE: native.size = key; return;
    case ASPECT: native.aspect = key; return;
    case LOCK: native.lock = key; return;
    default: assert(0);
    }
}
void ui_save_electronic_zoom_setting2c6_and_snapshot888(void) {}
void ui_apply_record_focus_preferences(void) {}
void ui_reset_and_save_electronic_zoom_position(int save) { (void)save; }
void ui_frame_set_field_113c8(int setting) { (void)setting; }
void ui_apply_selected_display_adjustment(unsigned int key) { (void)key; }
void ui_setting_flags_backup(void) {}
void ui_input_swap_state(int state) { (void)state; }

int main(void)
{
    struct FM_SettingValue catalog_value;
    uint32_t catalog_key;
    assert(FM_StockSettingsExr2_catalogValue(FM_Setting_IsoAutoMinimumShutter, 9, &catalog_value));
    assert(catalog_value.form == FM_SETTING_SHUTTER_SECONDS && catalog_value.fraction.denominator == 60);
    assert(FM_StockSettingsExr2_catalogKey(FM_Setting_IsoAutoMinimumShutter, catalog_value, &catalog_key) &&
        catalog_key == 9);
    assert(FM_StockSettingsExr2_catalogKey(FM_Setting_IsoAutoMinimumShutter,
        (struct FM_SettingValue){FM_SETTING_SHUTTER_SECONDS, {.fraction = {2, 120}}}, &catalog_key) && catalog_key == 9);
    assert(FM_StockSettingsExr2_catalogValue(FM_Setting_Iso, 30, &catalog_value) &&
        !strcmp(catalog_value.name, "auto3"));
    assert(FM_StockSettingsExr2_catalogKey(FM_Setting_Iso, catalog_value, &catalog_key) && catalog_key == 30);
    assert(!FM_StockSettingsExr2_catalogValue(FM_Setting_Iso, 5, &catalog_value));

    native.brightness = 3;
    native.color = 7;
    /* The service is ready once, when the UI task first asks. */
    task = 2;
    struct FM_StockSettings *service = FM_StockSettingsBody();
    assert(service && ready_count == 0);
    assert(FM_StockSettingsRestoreFocalLength(1) == FM_SETTING_SYNC_FAILED && native.tele == 0);
    task = 1;
    assert(FM_StockSettingsRestoreFocalLength(3) == FM_SETTING_SYNC_FAILED && native.tele == 0);
    assert(FM_StockSettingsRestoreFocalLength(1) == FM_SETTING_SYNC_COMMITTED && native.tele == 1);
    assert(FM_StockSettingsRestoreFocalLength(0) == FM_SETTING_SYNC_COMMITTED && native.tele == 0);
    assert(!native.checks && !tele_live_reads && !tele_availability_checks && !tele_publications && !ready_count);
    assert(FM_StockSettingsBody() == service && FM_StockSettingsBody() == service);
    assert(ready_count == 1 && ready_service == service);
    const struct FM_SettingRef brightness = {FM_SETTING(LcdBrightness), FM_SETTING_LIVE, 0, 0};
    const struct FM_SettingRef color = {FM_SETTING(LcdColor), FM_SETTING_LIVE, 0, 0};
    /* A caller holding the stock row asks by its native setting number. */
    assert(FM_StockSettingsNativeAvailability(service, BRIGHTNESS, 3) == 0);
    native.availability[3] = 2;
    assert(FM_StockSettingsNativeAvailability(service, BRIGHTNESS, 3) == 2);
    native.availability[3] = 3;
    assert(FM_StockSettingsNativeAvailability(service, BRIGHTNESS, 3) == 3);
    native.availability[3] = 0;
    assert(FM_StockSettingsNativeAvailability(0, BRIGHTNESS, 3) == -1);
    on_ui(false);
    assert(FM_StockSettingsNativeAvailability(service, BRIGHTNESS, 3) == -1);
    on_ui(true);
    struct FM_SettingDescription desc = FM_StockSettingsDescribeRef(service, brightness);
    assert(desc.support[FM_SETTING_READ] == FM_SETTING_SUPPORTED &&
        desc.support[FM_SETTING_CHOICES] == FM_SETTING_SUPPORTED &&
        desc.support[FM_SETTING_APPLY] == FM_SETTING_SUPPORTED &&
        desc.support[FM_SETTING_PREVIEW] == FM_SETTING_SUPPORTED &&
        desc.ordered_forms == FM_SETTING_VALUE_FORM(FM_SETTING_LCD_LEVEL));
    const struct FM_SettingRef bank = {FM_SETTING(LcdBrightness), FM_SETTING_BRACKET_BANK, 1, 0};
    assert(FM_StockSettingsDescribeRef(service, bank).support[FM_SETTING_READ] == FM_SETTING_UNSUPPORTED);
    /* A setting the body's facts do not name is not described. */
    assert(FM_StockSettingsDescribe(service, FM_SETTING(WhiteBalance)).support[FM_SETTING_READ] !=
        FM_SETTING_SUPPORTED);
    struct FM_SettingRead read;
    assert(FM_StockSettingsRead(service, brightness, FM_SETTING_PUBLISHED_READ, &read) == FM_SETTING_READ_DENIED &&
        !native.reads);
    assert(FM_StockSettingsRead(service, brightness, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK);
    assert(read.has_selected && read.selected == 3 && read.choice_count == 11 && read.availability.allowed);
    assert(FM_StockSettingsRead(service, color, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.has_selected && read.selected == 7);
    struct FM_SettingChoice choice;
    assert(FM_StockSettingsChoice(service, brightness, read.revision, 3, &choice) == FM_SETTING_READ_OK);
    assert(choice.key == 3 && choice.value.form == FM_SETTING_LCD_LEVEL && choice.value.number == -2 &&
        !strcmp(choice.presentation.caption.utf8, "-2"));
    struct FM_SettingSelection selection;
    struct FM_SettingValue level = {FM_SETTING_LCD_LEVEL, {.number = 2}};
    assert(FM_StockSettingsFindValue(service, color, read.revision, level, FM_SETTING_EXACT, &selection) &&
        selection.key == 7);
    native.availability[7] = 3;
    assert(FM_StockSettingsChoice(service, color, read.revision, 7, &choice) == FM_SETTING_READ_OK &&
        !choice.availability.shown && !choice.availability.allowed);
    native.availability[7] = -1;
    assert(FM_StockSettingsChoice(service, color, read.revision, 7, &choice) == FM_SETTING_READ_OK &&
        !choice.availability.shown && !choice.availability.allowed);
    native.availability[7] = 0;
    assert(FM_StockSettingsChoice(service, color, read.revision + 1, 7, &choice) == FM_SETTING_READ_STALE);
    native.brightness = 0x7ffffffeu;
    assert(FM_StockSettingsRead(service, brightness, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        !read.has_selected && !read.availability.allowed);
    native.brightness = 11;
    assert(FM_StockSettingsRead(service, brightness, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        !read.has_selected && !read.availability.allowed);
    native.brightness = 8;
    on_ui(false);
    unsigned int reads = native.reads, checks = native.checks;
    assert(FM_StockSettingsRead(service, brightness, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_DENIED);
    assert(FM_StockSettingsChoice(service, color, 1, 7, &choice) == FM_SETTING_READ_DENIED);
    assert(native.reads == reads && native.checks == checks);
    on_ui(true);

    const struct FM_SettingRef interval = {FM_SETTING(IntervalCount), FM_SETTING_LIVE, 0, 0};
    native.interval_count = 2;
    assert(FM_StockSettingsRead(service, interval, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.choice_count == 1000 && read.has_selected && read.selected == 2);
    assert(FM_StockSettingsFindValue(service, interval, read.revision,
        (struct FM_SettingValue){FM_SETTING_COUNT, {.number = 999}}, FM_SETTING_EXACT, &selection) &&
        selection.key == 999);
    assert(FM_StockSettingsFindName(service, interval, read.revision, "unlimited", &selection) &&
        selection.key == 0xffff);
    assert(FM_StockSettingsFindValue(service, interval, read.revision,
        (struct FM_SettingValue){FM_SETTING_COUNT, {.number = 42}}, FM_SETTING_EXACT, &selection) &&
        selection.key == 42);
    struct FM_SettingRequest request = FM_StockSettingsRestorePreference(service, interval, selection);
    assert(request.admission == FM_SETTING_ACCEPTED && native.interval_count == 42);
    selection = (struct FM_SettingSelection){900, read.revision};
    request = FM_StockSettingsApply(service, interval, selection);
    struct FM_SettingOutcome result;
    assert(request.admission == FM_SETTING_ACCEPTED && native.interval_count == 900 &&
        FM_StockSettingsOutcome(service, request.token, &result) && result.completion == FM_SETTING_COMMITTED);

    const struct FM_SettingRef lock = {FM_SETTING(AeAfLockMode), FM_SETTING_LIVE, 0, 0};
    native.lock = 1;
    assert(FM_StockSettingsRead(service, lock, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.choice_count == 2 && read.has_selected && read.selected == 1);
    assert(FM_StockSettingsChoice(service, lock, read.revision, 0, &choice) == FM_SETTING_READ_OK &&
        choice.key == 0 && choice.value.form == FM_SETTING_NAME && !strcmp(choice.value.name, "key_0") &&
        choice.presentation.caption.resource == 1196);
    request = FM_StockSettingsApply(service, lock, (struct FM_SettingSelection){0, read.revision});
    assert(request.admission == FM_SETTING_ACCEPTED && native.lock == 0);

    const struct FM_SettingRef tele = {FM_SETTING(DigitalFocalLength), FM_SETTING_LIVE, 0, 0};
    native.tele = 1;
    native.tele_effective = 2;
    assert(FM_StockSettingsRead(service, tele, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.choice_count == 3 && read.has_selected && read.selected == 1 && read.has_effective &&
        read.effective.form == FM_SETTING_NAME && !strcmp(read.effective.name, "50mm"));
    assert(FM_StockSettingsFindName(service, tele, read.revision, "28mm", &selection));
    request = FM_StockSettingsApply(service, tele, selection);
    assert(request.admission == FM_SETTING_ACCEPTED && native.tele == 0 && tele_publications == 1);
    /* The row-wide key does not gate a choice stock allows. */
    native.availability[0] = 2;
    assert(FM_StockSettingsFindName(service, tele, read.revision, "35mm", &selection) && selection.key == 1);
    request = FM_StockSettingsApply(service, tele, selection);
    assert(request.admission == FM_SETTING_ACCEPTED && native.tele == 1 && tele_publications == 2);
    native.availability[0] = 0;
    tele_available = 0;
    native.tele_effective = 1;
    assert(FM_StockSettingsRead(service, tele, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.has_selected && read.selected == 1 && !read.availability.allowed);
    assert(FM_StockSettingsFindName(service, tele, read.revision, "50mm", &selection));
    struct FM_SettingSelection stale = {selection.key, selection.revision + 1};
    assert(FM_StockSettingsRestorePreference(service, tele, stale).reason == FM_SETTING_STALE_REVISION);
    struct FM_SettingSelection missing = {99, selection.revision};
    assert(FM_StockSettingsRestorePreference(service, tele, missing).reason == FM_SETTING_INVALID_CHOICE);
    assert(FM_StockSettingsCommitName(service, tele.setting, "50mm") == FM_SETTING_SYNC_FAILED);
    assert(FM_StockSettingsCommitName(service, tele.setting, "bad") == FM_SETTING_SYNC_FAILED);
    assert(native.tele == 1 && native.tele_effective == 1 && tele_publications == 2);
    request = FM_StockSettingsRestorePreference(service, tele, selection);
    assert(request.admission == FM_SETTING_ACCEPTED && FM_StockSettingsOutcome(service, request.token, &result) &&
        result.completion == FM_SETTING_COMMITTED && native.tele == 2);
    assert(FM_StockSettingsRestoreFocalLength(0) == FM_SETTING_SYNC_COMMITTED && native.tele == 0);
    assert(FM_StockSettingsRestoreFocalLength(2) == FM_SETTING_SYNC_COMMITTED);
    assert(native.tele == 2 && native.tele_effective == 1 && tele_publications == 2);
    tele_available = 1;

    const struct FM_SettingRef quality = {FM_SETTING(ImageQuality), FM_SETTING_LIVE, 0, 0};
    native.quality = 2;
    assert(FM_StockSettingsRead(service, quality, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.has_selected && read.selected == 2 && read.choice_count == 5);
    assert(FM_StockSettingsChoice(service, quality, read.revision, 2, &choice) == FM_SETTING_READ_OK &&
        choice.value.form == FM_SETTING_NAME && !strcmp(choice.value.name, "fine_raw") &&
        choice.presentation.caption.resource == 823);
    assert(FM_StockSettingsFindName(service, quality, read.revision, "fine_raw", &selection) && selection.key == 2);
    assert(!FM_StockSettingsFindName(service, quality, read.revision, "2", &selection));
    native.quality = 0x7ffffffeu;
    assert(FM_StockSettingsRead(service, quality, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        !read.has_selected);
    native.quality = 2;
    desc = FM_StockSettingsDescribeRef(service, quality);
    assert(desc.support[FM_SETTING_APPLY] == FM_SETTING_SUPPORTED &&
        desc.support[FM_SETTING_PREVIEW] == FM_SETTING_SUPPORTED && !desc.preview_qualified);
    FM_SettingPreview preview;
    struct FM_SettingRequest started = FM_StockSettingsBeginPreview(service, quality, &preview);
    assert(started.admission == FM_SETTING_ACCEPTED && preview);
    struct FM_SettingRead tele_read;
    struct FM_SettingSelection tele_selection;
    assert(FM_StockSettingsRead(service, tele, FM_SETTING_UI_READ, &tele_read) == FM_SETTING_READ_OK &&
        FM_StockSettingsFindName(service, tele, tele_read.revision, "35mm", &tele_selection));
    assert(FM_StockSettingsRestorePreference(service, tele, tele_selection).reason == FM_SETTING_BUSY);
    assert(FM_StockSettingsRestoreFocalLength(1) ==
        FM_SETTING_SYNC_BUSY && native.tele == 2);
    struct FM_SettingSelection step = {3, 1};
    pending = 1;
    assert(FM_StockSettingsPreview(service, preview, step).admission == FM_SETTING_REFUSED);
    pending = 0;
    assert(FM_StockSettingsPreview(service, preview, step).admission == FM_SETTING_ACCEPTED && native.quality == 3);
    pending = 1;
    assert(FM_StockSettingsCancelPreview(service, preview).admission == FM_SETTING_REFUSED);
    pending = 0;
    struct FM_SettingRequest canceled = FM_StockSettingsCancelPreview(service, preview);
    assert(canceled.admission == FM_SETTING_ACCEPTED && native.quality == 2 &&
        FM_StockSettingsOutcome(service, canceled.token, &result) &&
        result.completion == FM_SETTING_COMMITTED && result.failure == FM_SETTING_RESTORED &&
        result.save == FM_SETTING_SAVE_PENDING);
    struct FM_SettingSelection applied = {4, 1};
    assert(FM_StockSettingsApply(service, quality, applied).admission == FM_SETTING_ACCEPTED && native.quality == 4);
    native.availability[4] = 2;
    applied.key = 0;
    assert(FM_StockSettingsApply(service, quality, applied).admission == FM_SETTING_ACCEPTED && native.quality == 0);
    native.availability[4] = 0;
    char extra_name[] = "super_fine", stand_in[] = "normal";
    struct FM_SettingChoice extra = {.key = 8, .saved_name = extra_name,
        .value = {FM_SETTING_NAME, {.name = extra_name}}, .added = true,
        .extension = {FM_SETTING_EXTENSION_BESIDE_FIELD, FM_SETTING_EXTENSION_SAVED_NAME, stand_in}};
    extra.extension.live = FM_SETTING_EXTENSION_IN_FIELD;
    assert(FM_StockSettingsEnroll(service, quality, 1, &extra) == FM_SETTING_INVALID_CHOICE);
    extra.extension.live = FM_SETTING_EXTENSION_BESIDE_FIELD;
    extra.extension.durable = FM_SETTING_EXTENSION_JOURNAL_SUBSTITUTION;
    assert(FM_StockSettingsEnroll(service, quality, 1, &extra) == FM_SETTING_INVALID_CHOICE);
    extra.extension.durable = FM_SETTING_EXTENSION_SAVED_NAME;
    assert(FM_StockSettingsEnroll(service, quality, 1, &extra) == FM_SETTING_REASON_NONE);
    assert(FM_StockSettingsDescribeRef(service, quality).witness == 0);
    assert(FM_StockSettingsChoice(service, quality, 1, 0, &choice) == FM_SETTING_READ_STALE);
    assert(FM_StockSettingsEnroll(service, quality, 1, &extra) == FM_SETTING_INVALID_CHOICE);
    extra_name[0] = stand_in[0] = 'X';
    assert(FM_StockSettingsRead(service, quality, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.choice_count == 6 && read.revision == 2);
    assert(FM_StockSettingsFindName(service, quality, read.revision, "super_fine", &selection) && selection.key == 8);
    request = FM_StockSettingsApply(service, quality, selection);
    assert(request.admission == FM_SETTING_ACCEPTED && native.quality == 8 &&
        FM_StockSettingsOutcome(service, request.token, &result) && result.completion == FM_SETTING_COMMITTED);

    /* A stock change the readback does not show leaves the group unresolved. */
    native.tele_ignore = true;
    assert(FM_StockSettingsRead(service, tele, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        FM_StockSettingsFindName(service, tele, read.revision, "28mm", &selection));
    request = FM_StockSettingsApply(service, tele, selection);
    assert(request.admission == FM_SETTING_ACCEPTED && FM_StockSettingsOutcome(service, request.token, &result) &&
        result.completion == FM_SETTING_FAILED && result.failure == FM_SETTING_UNRESOLVED);
    assert(FM_StockSettingsApply(service, tele, selection).reason == FM_SETTING_GROUP_UNRESOLVED);
    assert(FM_StockSettingsRestoreFocalLength(0) == FM_SETTING_SYNC_FAILED && native.tele == 2);

    const struct FM_SettingRef size = {FM_SETTING(ImageSize), FM_SETTING_LIVE, 0, 0};
    const struct FM_SettingRef aspect = {FM_SETTING(AspectRatio), FM_SETTING_LIVE, 0, 0};
    native.size = 5;
    native.aspect = 2;
    assert(FM_StockSettingsRead(service, size, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.has_selected && read.selected == 5 && read.choice_count == 3);
    assert(FM_StockSettingsChoice(service, size, read.revision, 1, &choice) == FM_SETTING_READ_OK &&
        choice.key == 5 && !strcmp(choice.saved_name, "medium") && !strcmp(choice.value.name, "medium"));
    request = FM_StockSettingsApply(service, size, (struct FM_SettingSelection){9, read.revision});
    assert(request.admission == FM_SETTING_ACCEPTED && native.size == 9 &&
        FM_StockSettingsOutcome(service, request.token, &result) && result.completion == FM_SETTING_COMMITTED);
    assert(FM_StockSettingsRead(service, aspect, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.has_selected && read.selected == 2 && read.choice_count == 3);
    assert(FM_StockSettingsChoice(service, aspect, read.revision, 1, &choice) == FM_SETTING_READ_OK &&
        choice.key == 2 && choice.value.form == FM_SETTING_ASPECT_RATIO && choice.value.fraction.numerator == 16 &&
        choice.value.fraction.denominator == 9);
    request = FM_StockSettingsApply(service, aspect, (struct FM_SettingSelection){3, read.revision});
    assert(request.admission == FM_SETTING_ACCEPTED && native.aspect == 3 &&
        FM_StockSettingsOutcome(service, request.token, &result) && result.completion == FM_SETTING_COMMITTED);

    const struct FM_SettingRef date = {FM_SETTING(DateFormat), FM_SETTING_LIVE, 0, 0};
    const struct FM_SettingRef interval_status = {FM_SETTING(IntervalStatus), FM_SETTING_LIVE, 0, 0};
    desc = FM_StockSettingsDescribeRef(service, date);
    assert(desc.support[FM_SETTING_READ] == FM_SETTING_SUPPORTED &&
        desc.support[FM_SETTING_CHOICES] == FM_SETTING_SUPPORTED &&
        desc.support[FM_SETTING_APPLY] == FM_SETTING_SUPPORTED &&
        desc.value_forms == FM_SETTING_VALUE_FORM(FM_SETTING_COUNT));
    native.profile[0] = 1;
    assert(FM_StockSettingsRead(service, date, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.has_selected && read.selected == 1 && read.choice_count == 3);
    assert(FM_StockSettingsChoice(service, date, read.revision, 2, &choice) == FM_SETTING_READ_OK &&
        choice.key == 2 && choice.value.form == FM_SETTING_COUNT && choice.value.number == 2 &&
        choice.availability.allowed);
    request = FM_StockSettingsApply(service, date, (struct FM_SettingSelection){2, read.revision});
    assert(request.admission == FM_SETTING_ACCEPTED && native.profile[0] == 2 &&
        FM_StockSettingsOutcome(service, request.token, &result) && result.completion == FM_SETTING_COMMITTED);
    native.profile_ignore = true;
    request = FM_StockSettingsApply(service, date, (struct FM_SettingSelection){0, read.revision});
    assert(request.admission == FM_SETTING_ACCEPTED && FM_StockSettingsOutcome(service, request.token, &result) &&
        result.completion == FM_SETTING_FAILED && result.failure == FM_SETTING_UNRESOLVED);
    assert(FM_StockSettingsRead(service, date, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK && read.unresolved);
    native.profile_ignore = false;
    desc = FM_StockSettingsDescribeRef(service, interval_status);
    assert(desc.support[FM_SETTING_READ] == FM_SETTING_SUPPORTED &&
        desc.support[FM_SETTING_APPLY] == FM_SETTING_UNSUPPORTED);
    request = FM_StockSettingsApply(service, interval_status, (struct FM_SettingSelection){0, 1});
    assert(request.admission == FM_SETTING_REJECTED && request.reason == FM_SETTING_OPERATION_UNSUPPORTED);

    /* Only stock's UI task, in supervisor mode with interrupts on, reaches stock. */
    task = 2;
    assert(FM_StockSettingsRead(service, brightness, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_DENIED);
    task = 1; core = 1;
    assert(FM_StockSettingsRead(service, brightness, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_DENIED);
    core = 0; status = 0x52;
    assert(FM_StockSettingsRead(service, brightness, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_DENIED);
    status = 0xd3;
    assert(FM_StockSettingsRead(service, brightness, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_DENIED);
    status = 0x53;
    const struct FM_SettingRef image_quality = {FM_SETTING(ImageQuality), FM_SETTING_LIVE, 0, 0};
    for (unsigned int i = 0; i < sizeof declared / sizeof declared[0]; ++i)
        assert(FM_StockSettingsEnroll(service, image_quality, (FM_SettingOwner)declared, &declared[i]) ==
            FM_SETTING_REASON_NONE);
    assert(FM_StockSettingsRead(service, quality, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.choice_count == 8);
    assert(FM_StockSettingsRead(service, brightness, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.has_selected && read.selected == 8);
    return 0;
}
