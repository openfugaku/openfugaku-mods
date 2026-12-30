/* The unbound XP5 part answers every operation as unsupported: each provider
 * function returns the value the platform-less service returned (settings.c),
 * and the service in front of it, linked here, gives the same answers. */
#include "target/fm_stock_settings_provider.h"

#include <stddef.h>
#include <stdio.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { printf("check.c:%d: %s\n", __LINE__, #condition); ++failures; } } while (0)

static struct { max_align_t alignment; } body_storage;
#define BODY ((struct FM_StockSettings *)&body_storage)
#define CBODY ((const struct FM_StockSettings *)&body_storage)

FM_STOCK_SETTING_DEFINE(Iso, NULL)

static const struct FM_SettingRef iso = {FM_SETTING(Iso), FM_SETTING_LIVE, 0, 0};
static const struct FM_SettingSelection selection = {2, 1};

static int none_supported(struct FM_SettingDescription description)
{
    for (size_t operation = 0; operation < FM_SETTING_OPERATION_COUNT; ++operation)
        if (description.support[operation] != FM_SETTING_UNKNOWN)
            return 0;
    return !description.value_forms && !description.ordered_forms && !description.change_coverage &&
        !description.witness && !description.lift_rules && !description.selected_read &&
        !description.effective_read && !description.startup_read && !description.published_read &&
        !description.preview_qualified;
}

static int unsupported_request(struct FM_SettingRequest request)
{
    return request.admission == FM_SETTING_REJECTED && request.reason == FM_SETTING_OPERATION_UNSUPPORTED &&
        request.token == 0;
}

static void provider_values(void)
{
    struct FM_SettingRead read;
    struct FM_SettingChoice choice;
    struct FM_SettingOutcome outcome;
    struct FM_SettingObserver observer = {0};
    struct FM_SettingRuleRequest rule = {0};
    struct FM_SettingPresentation presentation = {0};
    FM_SettingPreview session = 0;

    CHECK(none_supported(FM_StockSettings_providerDescribe(CBODY, FM_SETTING(Iso))));
    CHECK(none_supported(FM_StockSettings_providerDescribeRef(CBODY, iso)));
    CHECK(FM_StockSettings_providerRead(CBODY, iso, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_DENIED);
    CHECK(FM_StockSettings_providerChoice(CBODY, iso, 1, 0, &choice, true) == FM_SETTING_READ_DENIED);
    CHECK(FM_StockSettings_providerChoice(CBODY, iso, 1, 0, &choice, false) == FM_SETTING_READ_DENIED);
    CHECK(unsupported_request(FM_StockSettings_providerApply(BODY, iso, selection)));
    CHECK(unsupported_request(FM_StockSettings_providerRestorePreference(BODY, iso, selection)));
    CHECK(!FM_StockSettings_providerOutcome(CBODY, 1, &outcome));
    CHECK(unsupported_request(FM_StockSettings_providerBeginPreview(BODY, iso, &session)));
    CHECK(unsupported_request(FM_StockSettings_providerPreview(BODY, 1, selection, false)));
    CHECK(unsupported_request(FM_StockSettings_providerPreview(BODY, 1, selection, true)));
    CHECK(unsupported_request(FM_StockSettings_providerCancelPreview(BODY, 1)));
    CHECK(FM_StockSettings_providerRule(BODY, iso, &rule) == FM_SETTING_OPERATION_UNSUPPORTED);
    CHECK(FM_StockSettings_providerRelabel(BODY, iso, selection, &presentation) == FM_SETTING_OPERATION_UNSUPPORTED);
    CHECK(FM_StockSettings_providerEnroll(BODY, iso, 1, &choice) == FM_SETTING_OPERATION_UNSUPPORTED);
    CHECK(!FM_StockSettings_providerObserve(BODY, &observer));
    CHECK(FM_StockSettings_providerNativeAvailability(CBODY, 1, 2) == -1);
    FM_StockSettings_providerPresenterShows(BODY, iso, 1);
    FM_StockSettings_providerPresenterList(BODY, iso, true);
    CHECK(!FM_StockSettings_providerPresenterResumed(CBODY, iso));
}

static void service_answers(void)
{
    struct FM_SettingRead read;
    struct FM_SettingChoice choice;
    struct FM_SettingOutcome outcome;
    struct FM_SettingObserver observer = {0};
    FM_SettingPreview session = 0;

    CHECK(none_supported(FM_StockSettingsDescribe(CBODY, FM_SETTING(Iso))));
    CHECK(!FM_StockSettingsAvailable(CBODY, iso));
    CHECK(FM_StockSettingsRead(CBODY, iso, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_DENIED);
    CHECK(FM_StockSettingsChoice(CBODY, iso, 1, 0, &choice) == FM_SETTING_READ_DENIED);
    CHECK(unsupported_request(FM_StockSettingsApply(BODY, iso, selection)));
    CHECK(unsupported_request(FM_StockSettingsRestorePreference(BODY, iso, selection)));
    CHECK(!FM_StockSettingsOutcome(CBODY, 1, &outcome));
    CHECK(unsupported_request(FM_StockSettingsBeginPreview(BODY, iso, &session)));
    CHECK(unsupported_request(FM_StockSettingsPreview(BODY, 1, selection)));
    CHECK(unsupported_request(FM_StockSettingsCommitPreview(BODY, 1, selection)));
    CHECK(unsupported_request(FM_StockSettingsCancelPreview(BODY, 1)));
    CHECK(!FM_StockSettingsObserve(BODY, &observer));
    CHECK(FM_StockSettingsNativeAvailability(CBODY, 1, 2) == -1);
    CHECK(!FM_StockSettingsPresenterResumed(CBODY, iso));
}

int main(void)
{
    provider_values();
    service_answers();
    if (failures)
        printf("%d checks failed\n", failures);
    else
        printf("ok\n");
    return failures != 0;
}
