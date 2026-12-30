/* The properties part reads the value tables of four X-S20 settings: the row
 * index is the choice key, column 0 matches the stored value and column 3 is the
 * number. Everything else is unsupported in the description. */
#include "target/fm_stock_settings_provider.h"

#include <stddef.h>
#include <stdio.h>

#include "tables.h"

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { printf("check.c:%d: %s\n", __LINE__, #condition); ++failures; } } while (0)

static const int color_rows[][4] = {TABLE_COLOR_ROWS};
static const int sharpness_rows[][4] = {TABLE_SHARPNESS_ROWS};
static const int highlight_rows[][4] = {TABLE_HIGHLIGHT_TONE_ROWS};
static int shadow_rows[][4] = {TABLE_SHADOW_TONE_ROWS};

const int *fixture_value_maps[0xdf4];
static int stored;
static int asked_property = -1;

int menu_setting_get_raw(int setting, int index)
{
    asked_property = setting;
    CHECK(index == 0);
    return stored;
}

static struct { max_align_t alignment; } body_storage;
#define BODY ((struct FM_StockSettings *)&body_storage)
#define CBODY ((const struct FM_StockSettings *)&body_storage)

static struct FM_SettingRef live(const struct FM_StockSetting *setting)
{
    return (struct FM_SettingRef){setting, FM_SETTING_LIVE, 0, 0};
}

static struct FM_SettingRef bank_edit(const struct FM_StockSetting *setting)
{
    return (struct FM_SettingRef){setting, FM_SETTING_BANK_EDIT, 1, 1};
}

static int unsupported_request(struct FM_SettingRequest request)
{
    return request.admission == FM_SETTING_REJECTED && request.reason == FM_SETTING_OPERATION_UNSUPPORTED &&
        request.token == 0;
}

static void description(void)
{
    static const struct FM_StockSetting *const bound[] = {FM_SETTING(Color), FM_SETTING(Sharpness), FM_SETTING(HighlightTone),
        FM_SETTING(ShadowTone)};
    for (size_t i = 0; i < sizeof bound / sizeof *bound; ++i) {
        struct FM_SettingDescription described = FM_StockSettings_providerDescribe(CBODY, bound[i]);
        for (size_t operation = 0; operation < FM_SETTING_OPERATION_COUNT; ++operation)
            CHECK(described.support[operation] ==
                (operation == FM_SETTING_READ || operation == FM_SETTING_CHOICES ? FM_SETTING_SUPPORTED :
                 FM_SETTING_UNSUPPORTED));
        CHECK(described.selected_read && !described.startup_read && !described.published_read);
        CHECK(described.value_forms == FM_SETTING_VALUE_FORM(FM_SETTING_STEP_TENTHS));
        CHECK(described.ordered_forms == FM_SETTING_VALUE_FORM(FM_SETTING_STEP_TENTHS));
        CHECK(!described.change_coverage && !described.witness);
    }
    struct FM_SettingDescription other = FM_StockSettings_providerDescribe(CBODY, FM_SETTING(Iso));
    for (size_t operation = 0; operation < FM_SETTING_OPERATION_COUNT; ++operation)
        CHECK(other.support[operation] == FM_SETTING_UNKNOWN);
    struct FM_SettingRef bank = bank_edit(FM_SETTING(Color));
    struct FM_SettingDescription banked = FM_StockSettings_providerDescribeRef(CBODY, bank);
    for (size_t operation = 0; operation < FM_SETTING_OPERATION_COUNT; ++operation)
        CHECK(banked.support[operation] == FM_SETTING_UNSUPPORTED);
}

static void reads(void)
{
    struct FM_SettingRead read;
    /* Color: stored 0 sits at row 4 (zero); stored 3 at row 0 (+4). */
    stored = 0;
    CHECK(FM_StockSettings_providerRead(CBODY, live(FM_SETTING(Color)), FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK);
    CHECK(asked_property == TABLE_COLOR_ID);
    CHECK(read.choice_count == 9 && read.has_selected && read.selected == 4 && read.revision == 1);
    CHECK(read.availability.shown && read.availability.allowed && !read.has_effective && !read.unresolved);
    stored = 3;
    CHECK(FM_StockSettings_providerRead(CBODY, live(FM_SETTING(Color)), FM_SETTING_VALUE_READ, &read) == FM_SETTING_READ_OK);
    CHECK(read.has_selected && read.selected == 0);
    /* A stored value no row carries has no selected choice. */
    stored = 77;
    CHECK(FM_StockSettings_providerRead(CBODY, live(FM_SETTING(Color)), FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK);
    CHECK(!read.has_selected && read.choice_count == 9);
    /* Highlight tone: stored 0 is the last row (-2), stored 4 the zero row (row 8). */
    stored = 0;
    CHECK(FM_StockSettings_providerRead(CBODY, live(FM_SETTING(HighlightTone)), FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK);
    CHECK(asked_property == TABLE_HIGHLIGHT_TONE_ID && read.choice_count == 13 && read.selected == 12);
    stored = 4;
    CHECK(FM_StockSettings_providerRead(CBODY, live(FM_SETTING(HighlightTone)), FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK);
    CHECK(read.selected == 8);
    /* Contexts and references the part does not answer. */
    CHECK(FM_StockSettings_providerRead(CBODY, live(FM_SETTING(Color)), FM_SETTING_STARTUP_READ, &read) == FM_SETTING_READ_DENIED);
    CHECK(FM_StockSettings_providerRead(CBODY, live(FM_SETTING(Color)), FM_SETTING_PUBLISHED_READ, &read) == FM_SETTING_READ_DENIED);
    CHECK(FM_StockSettings_providerRead(CBODY, live(FM_SETTING(Iso)), FM_SETTING_UI_READ, &read) == FM_SETTING_READ_INVALID);
    CHECK(FM_StockSettings_providerRead(CBODY, bank_edit(FM_SETTING(Color)),
        FM_SETTING_UI_READ, &read) == FM_SETTING_READ_INVALID);
}

static void choices(void)
{
    struct FM_SettingChoice choice;
    for (size_t row = 0; row < sizeof color_rows / sizeof *color_rows - 1; ++row) {
        CHECK(FM_StockSettings_providerChoice(CBODY, live(FM_SETTING(Color)), 1, row, &choice, true) == FM_SETTING_READ_OK);
        CHECK(choice.key == row && choice.value.form == FM_SETTING_STEP_TENTHS &&
            choice.value.number == color_rows[row][3] && !choice.saved_name);
    }
    CHECK(FM_StockSettings_providerChoice(CBODY, live(FM_SETTING(Color)), 1, 9, &choice, false) == FM_SETTING_READ_INVALID);
    CHECK(FM_StockSettings_providerChoice(CBODY, live(FM_SETTING(Color)), 2, 0, &choice, false) == FM_SETTING_READ_STALE);
    CHECK(FM_StockSettings_providerChoice(CBODY, live(FM_SETTING(Iso)), 1, 0, &choice, false) == FM_SETTING_READ_INVALID);
    for (size_t row = 0; row < sizeof highlight_rows / sizeof *highlight_rows - 1; ++row) {
        CHECK(FM_StockSettings_providerChoice(CBODY, live(FM_SETTING(HighlightTone)), 1, row, &choice, false) == FM_SETTING_READ_OK);
        CHECK(choice.key == row && choice.value.number == highlight_rows[row][3]);
    }
    for (size_t row = 0; row < sizeof sharpness_rows / sizeof *sharpness_rows - 1; ++row) {
        CHECK(FM_StockSettings_providerChoice(CBODY, live(FM_SETTING(Sharpness)), 1, row, &choice, false) == FM_SETTING_READ_OK);
        CHECK(choice.key == row && choice.value.number == sharpness_rows[row][3]);
    }

    /* A row without a number is not offered and keeps the later keys. */
    shadow_rows[2][3] = 0x7ffffffe;
    struct FM_SettingRead read;
    stored = shadow_rows[3][0];
    CHECK(FM_StockSettings_providerRead(CBODY, live(FM_SETTING(ShadowTone)), FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK);
    CHECK(read.choice_count == 12 && read.has_selected && read.selected == 3);
    CHECK(FM_StockSettings_providerChoice(CBODY, live(FM_SETTING(ShadowTone)), 1, 2, &choice, false) == FM_SETTING_READ_OK);
    CHECK(choice.key == 3 && choice.value.number == shadow_rows[3][3]);
    CHECK(FM_StockSettings_providerChoice(CBODY, live(FM_SETTING(ShadowTone)), 1, 12, &choice, false) == FM_SETTING_READ_INVALID);
    stored = shadow_rows[2][0];
    CHECK(FM_StockSettings_providerRead(CBODY, live(FM_SETTING(ShadowTone)), FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK);
    CHECK(!read.has_selected);
}

static void unsupported_operations(void)
{
    struct FM_SettingOutcome outcome;
    struct FM_SettingObserver observer = {0};
    struct FM_SettingRuleRequest rule = {0};
    struct FM_SettingPresentation presentation = {0};
    struct FM_SettingChoice choice = {0};
    FM_SettingPreview session = 0;
    struct FM_SettingSelection selection = {1, 1};
    struct FM_SettingRef color = live(FM_SETTING(Color));

    CHECK(unsupported_request(FM_StockSettings_providerApply(BODY, color, selection)));
    CHECK(unsupported_request(FM_StockSettings_providerRestorePreference(BODY, color, selection)));
    CHECK(!FM_StockSettings_providerOutcome(CBODY, 1, &outcome));
    CHECK(unsupported_request(FM_StockSettings_providerBeginPreview(BODY, color, &session)));
    CHECK(unsupported_request(FM_StockSettings_providerPreview(BODY, 1, selection, true)));
    CHECK(unsupported_request(FM_StockSettings_providerCancelPreview(BODY, 1)));
    CHECK(FM_StockSettings_providerRule(BODY, color, &rule) == FM_SETTING_OPERATION_UNSUPPORTED);
    CHECK(FM_StockSettings_providerRelabel(BODY, color, selection, &presentation) == FM_SETTING_OPERATION_UNSUPPORTED);
    CHECK(FM_StockSettings_providerEnroll(BODY, color, 1, &choice) == FM_SETTING_OPERATION_UNSUPPORTED);
    CHECK(!FM_StockSettings_providerObserve(BODY, &observer));
    CHECK(FM_StockSettings_providerNativeAvailability(CBODY, 1, 2) == -1);
    FM_StockSettings_providerPresenterShows(BODY, color, 1);
    FM_StockSettings_providerPresenterList(BODY, color, true);
    CHECK(!FM_StockSettings_providerPresenterResumed(CBODY, color));
    CHECK(FM_StockSettingsBody() != NULL);
}

int main(void)
{
    fixture_value_maps[TABLE_COLOR_ID] = &color_rows[0][0];
    fixture_value_maps[TABLE_SHARPNESS_ID] = &sharpness_rows[0][0];
    fixture_value_maps[TABLE_HIGHLIGHT_TONE_ID] = &highlight_rows[0][0];
    fixture_value_maps[TABLE_SHADOW_TONE_ID] = &shadow_rows[0][0];
    description();
    reads();
    choices();
    unsupported_operations();
    if (failures)
        printf("%d checks failed\n", failures);
    else
        printf("ok\n");
    return failures != 0;
}
