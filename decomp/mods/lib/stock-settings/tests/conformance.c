#include "stock_settings_host.h"
#include "stock_settings_cases.h"

#include <assert.h>
#include <string.h>

static const struct FM_SettingRef films = {FM_SETTING(FilmSimulation), FM_SETTING_LIVE, 0, 0};
static const struct FM_SettingRef iso = {FM_SETTING(Iso), FM_SETTING_LIVE, 0, 0};
static const struct FM_SettingRef wb = {FM_SETTING(WhiteBalance), FM_SETTING_LIVE, 0, 0};
static const struct FM_SettingRef red = {FM_SETTING(WhiteBalanceRed), FM_SETTING_LIVE, 0, 0};
static const struct FM_SettingRef blue = {FM_SETTING(WhiteBalanceBlue), FM_SETTING_LIVE, 0, 0};
static const struct FM_SettingRef fn1 = {FM_SETTING(FnAssignment), FM_SETTING_FUNCTION_BUTTON, 1, 0};
static const struct FM_SettingRef fn2 = {FM_SETTING(FnAssignment), FM_SETTING_FUNCTION_BUTTON, 2, 0};

struct Notices {
    struct FM_SettingChange last;
    unsigned int changes, actions, restores;
};

static void on_change(void *context, const struct FM_SettingChange *notice)
{
    struct Notices *notes = context;
    notes->last = *notice;
    ++notes->changes;
}

static void on_actions(void *context, struct FM_SettingRef ref)
{
    struct Notices *notes = context;
    assert(ref.setting->id);
    ++notes->actions;
}

static void on_restore(void *context, struct FM_SettingRef ref)
{
    struct Notices *notes = context;
    assert(ref.setting->id);
    ++notes->restores;
}

static void attach(struct HostStockSettings *host, struct Notices *notices)
{
    *notices = (struct Notices){0};
    struct FM_SettingObserver observer = {on_change, on_actions, on_restore, notices};
    assert(FM_StockSettingsObserve(&host->service, &observer));
}

static struct FM_SettingRead read(struct HostStockSettings *host, struct FM_SettingRef ref)
{
    struct FM_SettingRead value;
    assert(FM_StockSettingsRead(&host->service, ref, FM_SETTING_UI_READ, &value) == FM_SETTING_READ_OK);
    return value;
}

static struct FM_SettingSelection selection(struct HostStockSettings *host, struct FM_SettingRef ref, uint32_t key)
{
    return (struct FM_SettingSelection){key, read(host, ref).revision};
}

static void expect(struct HostStockSettings *host, struct FM_SettingRequest req,
    enum FM_SettingCompletion completion, enum FM_SettingFailureState failure, enum FM_SettingSave save)
{
    struct FM_SettingOutcome outcome;
    assert(req.admission == FM_SETTING_ACCEPTED && req.token);
    assert(FM_StockSettingsOutcome(&host->service, req.token, &outcome));
    assert(outcome.completion == completion && outcome.failure == failure && outcome.save == save);
}

static void refused(struct FM_SettingRequest request, enum FM_SettingAdmission admission, enum FM_SettingReason reason)
{
    assert(request.admission == admission && request.reason == reason && !request.token);
}

static struct FM_SettingRequest apply(struct HostStockSettings *host, struct FM_SettingRef ref, uint32_t key)
{
    return FM_StockSettingsApply(&host->service, ref, selection(host, ref, key));
}

static struct FM_SettingChoice addition(const char *name, uint32_t key)
{
    return (struct FM_SettingChoice){
        .key = key, .saved_name = name, .value = {FM_SETTING_FILM_NAME, {.film = name}},
        .availability = {.requested_shown = true, .shown = true},
        .added = true,
        .extension = {FM_SETTING_EXTENSION_BESIDE_FIELD, FM_SETTING_EXTENSION_SAVED_NAME, "provia"},
    };
}

static void support_and_lookup(void)
{
    struct HostStockSettings host;
    HostStockSettingsInit(&host);
    struct FM_StockSettings *settings = &host.service;
    assert(FM_StockSettingsDescribe(settings, FM_SETTING(Heif)).support[FM_SETTING_READ] == FM_SETTING_ABSENT);
    assert(FM_StockSettingsDescribe(settings, FM_SETTING(Clarity)).support[FM_SETTING_READ] == FM_SETTING_UNSUPPORTED);
    assert(FM_StockSettingsDescribe(settings, FM_SETTING(Iso)).support[FM_SETTING_READ] == FM_SETTING_SUPPORTED);
    host.catalog = false;
    assert(FM_StockSettingsDescribe(settings, FM_SETTING(Iso)).support[FM_SETTING_READ] == FM_SETTING_UNKNOWN);
    host.catalog = true;
#define SETTING_ENTRY(name) FM_SETTING(name),
    static const struct FM_StockSetting *const all[] = {FM_STOCK_SETTINGS(SETTING_ENTRY)};
#undef SETTING_ENTRY
    unsigned int count = 0;
    for (size_t i = 0; i < sizeof all / sizeof all[0]; ++i) {
        struct FM_SettingDescription description = FM_StockSettingsDescribe(settings, all[i]);
        for (size_t operation = 0; operation < FM_SETTING_OPERATION_COUNT; ++operation)
            if (description.support[operation] == FM_SETTING_SUPPORTED) { ++count; break; }
    }
    assert(count == 13);
    struct FM_SettingRead value = read(&host, iso);
    assert(value.has_selected && value.selected == 2);
    assert(value.has_effective && value.effective.form == FM_SETTING_SENSITIVITY && value.effective.number == 640);
    host.value[HOST_ISO].selected_present = false;
    assert(!read(&host, iso).has_selected && read(&host, iso).choice_count == 2);

    struct FM_SettingSelection picked;
    struct FM_SettingDescription iso_description = FM_StockSettingsDescribe(settings, FM_SETTING(Iso));
    assert(iso_description.value_forms & FM_SETTING_VALUE_FORM(FM_SETTING_NAME));
    assert(iso_description.value_forms & FM_SETTING_VALUE_FORM(FM_SETTING_SENSITIVITY));
    struct FM_SettingValue manual_iso = {FM_SETTING_SENSITIVITY, {.number = 400}};
    assert(FM_StockSettingsFindValue(settings, iso, 1, manual_iso, FM_SETTING_EXACT, &picked) && picked.key == 3);
    struct FM_SettingValue neutral = {FM_SETTING_WB_RED_SHIFT, {.number = 0}};
    assert(!FM_StockSettingsFindValue(settings, red, 1, neutral, FM_SETTING_EXACT, &picked));
    assert(FM_StockSettingsFindValue(settings, red, 1, neutral, FM_SETTING_NEAREST, &picked) && picked.key == 1);
    assert(!FM_StockSettingsFindValue(settings, red, 1, neutral, (enum FM_SettingLookup)42, &picked));
    host.ordered = false;
    assert(!FM_StockSettingsFindValue(settings, red, 1, neutral, FM_SETTING_NEAREST, &picked));
    host.ordered = true;
    struct FM_SettingValue wrong_domain = {FM_SETTING_WB_BLUE_SHIFT, {.number = 10}};
    assert(!FM_StockSettingsFindValue(settings, red, 1, wrong_domain, FM_SETTING_NEAREST, &picked));
    neutral.number = 10;
    assert(FM_StockSettingsFindValue(settings, red, 1, neutral, FM_SETTING_EXACT, &picked) && picked.key == 2);
    struct FM_SettingRef highlight = {FM_SETTING(HighlightTone), FM_SETTING_LIVE, 0, 0};
    struct FM_SettingValue half_step = {FM_SETTING_STEP_TENTHS, {.number = -5}};
    assert(FM_StockSettingsFindValue(settings, highlight, 1, half_step, FM_SETTING_EXACT, &picked) && picked.key == 1);
    half_step.number = 5;
    assert(FM_StockSettingsFindValue(settings, highlight, 1, half_step, FM_SETTING_EXACT, &picked) && picked.key == 3);
    struct FM_SettingValue wb_mode = {FM_SETTING_NAME, {.name = "kelvin"}};
    assert(FM_StockSettingsFindValue(settings, wb, 1, wb_mode, FM_SETTING_EXACT, &picked) && picked.key == 2);
    FM_SettingPreview preview;
    refused(FM_StockSettingsBeginPreview(settings, iso, &preview), FM_SETTING_REJECTED,
        FM_SETTING_OPERATION_UNSUPPORTED);
}

static void instances_and_lifetimes(void)
{
    struct HostStockSettings host;
    HostStockSettingsInit(&host);
    struct FM_SettingRef bad = fn1;
    bad.target = 3;
    assert(FM_StockSettingsDescribeRef(&host.service, fn1).support[FM_SETTING_READ] == FM_SETTING_SUPPORTED);
    struct FM_SettingRef live_fn = {FM_SETTING(FnAssignment), FM_SETTING_LIVE, 0, 0};
    assert(FM_StockSettingsDescribeRef(&host.service, live_fn).support[FM_SETTING_READ] == FM_SETTING_UNSUPPORTED);
    refused(FM_StockSettingsApply(&host.service, bad, (struct FM_SettingSelection){1, 1}),
        FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
    struct FM_SettingRuleRequest fn_hold = {.rule = FM_SETTING_HOLD_DISALLOWED, .owner = 1, .active = true};
    assert(!FM_StockSettingsRule(&host.service, fn1, &fn_hold));
    assert(!read(&host, fn1).availability.allowed && read(&host, fn2).availability.allowed);
    fn_hold.active = false;
    assert(!FM_StockSettingsRule(&host.service, fn1, &fn_hold));
    struct FM_SettingRequest request = apply(&host, fn1, 2);
    host.selector = 2;
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    expect(&host, request, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_COMMITTED);
    assert(read(&host, fn1).selected == 2 && read(&host, fn2).selected == 1);
    struct FM_SettingRef profile = FM_StockSettingsIsoAutoRef(FM_SETTING(IsoAutoBase), FM_SETTING_ISO_AUTO2);
    assert(profile.setting == FM_SETTING(IsoAutoBase) && profile.instance == FM_SETTING_ISO_AUTO_PROFILE &&
        profile.target == FM_SETTING_ISO_AUTO2 && !profile.session);
    struct FM_SettingRef other_profile = FM_StockSettingsIsoAutoRef(FM_SETTING(IsoAutoBase), FM_SETTING_ISO_AUTO1);
    struct FM_SettingRef maximum = FM_StockSettingsIsoAutoRef(FM_SETTING(IsoAutoMaximum), FM_SETTING_ISO_AUTO2);
    struct FM_SettingRef shutter = FM_StockSettingsIsoAutoRef(FM_SETTING(IsoAutoMinimumShutter), FM_SETTING_ISO_AUTO2);
    struct FM_SettingRequest profile_write = apply(&host, profile, 2);
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    expect(&host, profile_write, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_COMMITTED);
    assert(read(&host, profile).selected == 2 && read(&host, other_profile).selected == 1 &&
        read(&host, maximum).selected == 1 && read(&host, iso).selected == 2);
    struct FM_SettingValue time = {FM_SETTING_SHUTTER_SECONDS, {.fraction = {1, 40}}};
    struct FM_SettingSelection time_selection;
    assert(!FM_StockSettingsFindValue(&host.service, shutter, 1, time, FM_SETTING_EXACT, &time_selection));
    assert(FM_StockSettingsFindValue(&host.service, shutter, 1, time, FM_SETTING_NEAREST, &time_selection) &&
        time_selection.key == 1); /* 1/40 lies equally far from 1/60 and 1/30. */
    time.fraction.numerator = 2; time.fraction.denominator = 60;
    assert(FM_StockSettingsFindValue(&host.service, shutter, 1, time, FM_SETTING_EXACT, &time_selection) &&
        time_selection.key == 2);
    time.fraction.numerator = UINT32_MAX; time.fraction.denominator = 1;
    assert(FM_StockSettingsFindValue(&host.service, shutter, 1, time, FM_SETTING_NEAREST, &time_selection) &&
        time_selection.key == 4);
    time.fraction.denominator = 0;
    assert(!FM_StockSettingsFindValue(&host.service, shutter, 1, time, FM_SETTING_EXACT, &time_selection));
    struct FM_SettingRead invalid_profile_read;
    struct FM_SettingRef invalid_profile = FM_StockSettingsIsoAutoRef(FM_SETTING(Iso), FM_SETTING_ISO_AUTO2);
    assert(FM_StockSettingsRead(&host.service, invalid_profile, FM_SETTING_UI_READ, &invalid_profile_read) ==
        FM_SETTING_READ_INVALID);
    invalid_profile = FM_StockSettingsIsoAutoRef(FM_SETTING(IsoAutoBase), 4);
    assert(FM_StockSettingsRead(&host.service, invalid_profile, FM_SETTING_UI_READ, &invalid_profile_read) ==
        FM_SETTING_READ_INVALID);
    struct FM_SettingRef bank = FM_StockSettingsBankEditRef(FM_SETTING(FilmSimulation), 0, host.bank_session);
    for (int b = 0; b < 2; ++b) {
        for (int position = 0; position < 3; ++position) {
            struct FM_SettingRef bracket = FM_StockSettingsBracketRef(FM_SETTING(FilmSimulation), b, position);
            assert(bracket.instance == FM_SETTING_BRACKET_BANK && bracket.target == (uint32_t)(b * 3 + position + 1));
            assert(read(&host, bracket).selected == 1);
            struct FM_SettingRequest bracket_write = apply(&host, bracket, 2);
            assert(HostStockSettingsDispatch(&host));
            HostStockSettingsComplete(&host, HOST_WITNESSED);
            expect(&host, bracket_write, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_COMMITTED);
            assert(read(&host, bracket).selected == 2);
        }
    }
    struct FM_SettingRef first_bracket = FM_StockSettingsBracketRef(
        FM_SETTING(FilmSimulation), FM_SETTING_BRACKET_BANK_1, FM_SETTING_BRACKET_FIRST);
    request = apply(&host, first_bracket, 1);
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    assert(read(&host, FM_StockSettingsBracketRef(FM_SETTING(FilmSimulation),
        FM_SETTING_BRACKET_BANK_2, FM_SETTING_BRACKET_THIRD)).selected == 2);
    request = apply(&host, bank, 2);
    host.bank_session += 2; /* Close the bank and open the same bank again. */
    assert(!HostStockSettingsDispatch(&host));
    expect(&host, request, FM_SETTING_FAILED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    bank.session = host.bank_session;
    assert(read(&host, bank).selected == 1);
    request = apply(&host, bank, 2);
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    expect(&host, request, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    assert(read(&host, bank).selected == 2 && HostStockSettingsPersistence(&host, HOST_BANK) == 1);
    assert(read(&host, films).selected == 1);
    request = apply(&host, bank, 1);
    assert(HostStockSettingsDispatch(&host));
    ++host.bank_session;
    expect(&host, request, FM_SETTING_PENDING, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    expect(&host, request, FM_SETTING_FAILED, FM_SETTING_UNRESOLVED, FM_SETTING_SAVE_NONE);
}

static void snapshots_and_names(void)
{
    struct HostStockSettings host;
    struct Notices seen;
    HostStockSettingsInit(&host);
    attach(&host, &seen);
    struct FM_StockSettings *settings = &host.service;
    HostStockSettingsPicker(&host, true);
    struct FM_SettingRead open = read(&host, films);
    struct FM_SettingSelection native_row;
    assert(FM_StockSettingsFindName(settings, films, open.revision, "legacy-classic", &native_row));
    struct FM_SettingValue alias = {FM_SETTING_FILM_NAME, {.film = "legacy-classic"}};
    assert(FM_StockSettingsFindValue(settings, films, open.revision, alias, FM_SETTING_EXACT, &native_row));
    assert(native_row.key == 2);
    struct FM_SettingValue original = host.films[0].value;
    host.films[0].value = (struct FM_SettingValue){FM_SETTING_ASPECT_RATIO, {.fraction = {3, 2}}};
    struct FM_SettingValue aspect = {FM_SETTING_ASPECT_RATIO, {.fraction = {3, 2}}};
    assert(FM_StockSettingsFindValue(settings, films, open.revision, aspect, FM_SETTING_EXACT, &native_row) &&
        native_row.key == 1);
    assert(!FM_StockSettingsFindValue(settings, films, open.revision, aspect, FM_SETTING_NEAREST, &native_row));
    aspect.fraction.numerator = 6; aspect.fraction.denominator = 4;
    assert(!FM_StockSettingsFindValue(settings, films, open.revision, aspect, FM_SETTING_EXACT, &native_row));
    host.films[0].value = original;
    const char *duplicate_alias[] = {"legacy-classic"};
    host.films[0].aliases = duplicate_alias;
    host.films[0].alias_count = 1;
    assert(!FM_StockSettingsFindName(settings, films, open.revision, "legacy-classic", &native_row));
    assert(!FM_StockSettingsFindValue(settings, films, open.revision, alias, FM_SETTING_EXACT, &native_row));
    host.films[0].aliases = NULL;
    host.films[0].alias_count = 0;
    assert(FM_StockSettingsFindName(settings, films, open.revision, "legacy-classic", &native_row));
    struct FM_SettingRequest queued = FM_StockSettingsApply(settings, films, native_row);
    HostStockSettingsReplaceFilm(&host, addition("new-film", 2));
    struct FM_SettingRead replaced = read(&host, films);
    assert(replaced.revision != open.revision && replaced.choice_count == open.choice_count);
    struct FM_SettingChoice choice;
    assert(FM_StockSettingsChoice(settings, films, open.revision, 1, &choice) == FM_SETTING_READ_STALE);
    /* Dispatch the key from the native picker that was already open. */
    refused(HostStockSettingsNativePickerApply(&host, native_row.key), FM_SETTING_REJECTED, FM_SETTING_STALE_REVISION);
    assert(!HostStockSettingsDispatch(&host));
    expect(&host, queued, FM_SETTING_FAILED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    assert(!FM_StockSettingsFindName(settings, films, replaced.revision, "classic", &native_row));
    assert(FM_StockSettingsFindName(settings, films, replaced.revision, "new-film", &native_row));
    assert(read(&host, films).selected == 1 && seen.actions == 1 && !seen.changes);
}

static void saved_identity_rekeys(void)
{
    struct HostStockSettings host;
    HostStockSettingsInit(&host);
    struct FM_SettingRead before = read(&host, films);
    struct FM_SettingSelection old_selection, new_selection;
    struct FM_SettingValue value = {FM_SETTING_FILM_NAME, {.film = "classic"}};
    assert(FM_StockSettingsFindValue(&host.service, films, before.revision, value,
        FM_SETTING_EXACT, &old_selection) && old_selection.key == 2);
    HostStockSettingsReplaceFilm(&host, addition("classic", 8));
    struct FM_SettingRead after = read(&host, films);
    assert(after.choice_count == before.choice_count && after.revision != before.revision);
    refused(FM_StockSettingsApply(&host.service, films, old_selection), FM_SETTING_REJECTED, FM_SETTING_STALE_REVISION);
    assert(FM_StockSettingsFindName(&host.service, films, after.revision, "classic", &new_selection) &&
        new_selection.key == 8);
    assert(FM_StockSettingsFindValue(&host.service, films, after.revision, value,
        FM_SETTING_EXACT, &new_selection) && new_selection.key == 8);
}

static void hidden_identity_replacement(void)
{
    struct HostStockSettings host;
    HostStockSettingsInit(&host);
    struct FM_SettingRuleRequest hide = {.rule = FM_SETTING_HIDE, .owner = 1, .choice_only = true,
        .selection = selection(&host, films, 2), .active = true};
    assert(!FM_StockSettingsRule(&host.service, films, &hide));
    HostStockSettingsReplaceFilm(&host, addition("new-film", 2));
    struct FM_SettingChoice choice;
    assert(!FM_StockSettingsChoice(&host.service, films, host.revision, 1, &choice));
    assert(choice.availability.shown);
    HostStockSettingsReplaceFilm(&host, addition("classic", 2));
    assert(!FM_StockSettingsChoice(&host.service, films, host.revision, 1, &choice));
    assert(!choice.availability.shown);
}

static void held_identity_replacement(void)
{
    struct HostStockSettings host;
    HostStockSettingsInit(&host);
    struct FM_SettingRuleRequest hold = {.rule = FM_SETTING_HOLD_DISALLOWED, .owner = 1, .choice_only = true,
        .selection = selection(&host, films, 2), .active = true};
    assert(!FM_StockSettingsRule(&host.service, films, &hold));
    HostStockSettingsReplaceFilm(&host, addition("new-film", 2));
    struct FM_SettingChoice choice;
    assert(!FM_StockSettingsChoice(&host.service, films, host.revision, 1, &choice) && choice.availability.allowed);
    assert(FM_StockSettingsRule(&host.service, films, &hold) == FM_SETTING_STALE_REVISION);
    HostStockSettingsReplaceFilm(&host, addition("classic", 8));
    assert(!FM_StockSettingsChoice(&host.service, films, host.revision, 1, &choice) && !choice.availability.allowed);
}

static void availability_and_preview(void)
{
    struct HostStockSettings host;
    struct Notices seen;
    HostStockSettingsInit(&host);
    attach(&host, &seen);
    struct FM_StockSettings *settings = &host.service;
    HostStockSettingsReplaceFilm(&host, addition("restricted", 9));
    HostStockSettingsPicker(&host, true);
    struct FM_SettingSelection pick = selection(&host, films, 9);
    struct FM_SettingRuleRequest request = {
        .rule = FM_SETTING_HIDE, .owner = 1, .choice_only = true, .selection = pick, .active = true,
    };
    assert(FM_StockSettingsRule(settings, wb, &request) == FM_SETTING_OPERATION_UNSUPPORTED);
    assert(!FM_StockSettingsRule(settings, films, &request));
    request.owner = 2;
    assert(!FM_StockSettingsRule(settings, films, &request));
    request.owner = 1;
    request.active = false;
    assert(!FM_StockSettingsRule(settings, films, &request));
    request.owner = 2;
    request.active = true;
    struct FM_SettingChoice choice;
    assert(!FM_StockSettingsChoice(settings, films, pick.revision, 1, &choice));
    assert(!choice.availability.requested_shown && choice.availability.shown && !choice.availability.allowed);
    HostStockSettingsPicker(&host, false);
    pick = selection(&host, films, 9);
    assert(!FM_StockSettingsChoice(settings, films, pick.revision, 1, &choice));
    assert(!choice.availability.shown && !choice.availability.allowed);
    request.rule = FM_SETTING_LIFT_STOCK_RULE;
    request.selection = pick;
    assert(FM_StockSettingsRule(settings, films, &request) == FM_SETTING_OPERATION_UNSUPPORTED);
    host.can_lift = true;
    assert(FM_StockSettingsRule(settings, films, &request) == FM_SETTING_OPERATION_UNSUPPORTED);
    request.stock_rule = FM_SETTING_STOCK_RULE_RAW_COMPATIBILITY;
    assert(!FM_StockSettingsRule(settings, films, &request));
    assert(!FM_StockSettingsChoice(settings, films, pick.revision, 1, &choice));
    assert(!choice.availability.shown && choice.availability.allowed);

    FM_SettingPreview session, other;
    expect(&host, FM_StockSettingsBeginPreview(settings, films, &session),
        FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    refused(FM_StockSettingsBeginPreview(settings, films, &other), FM_SETTING_REFUSED, FM_SETTING_BUSY);
    struct FM_SettingRequest step = FM_StockSettingsPreview(settings, session, pick);
    request.rule = FM_SETTING_HOLD_DISALLOWED;
    request.owner = 2;
    strcpy(request.reason.utf8, "Locked");
    request.artwork = 7;
    assert(!FM_StockSettingsRule(settings, films, &request));
    request.owner = 3;
    assert(!FM_StockSettingsRule(settings, films, &request));
    request.owner = 2;
    request.active = false;
    assert(!FM_StockSettingsRule(settings, films, &request));
    assert(!FM_StockSettingsChoice(settings, films, pick.revision, 1, &choice));
    assert(!choice.availability.allowed && choice.availability.reason_artwork == 7);
    assert(!HostStockSettingsDispatch(&host));
    expect(&host, step, FM_SETTING_FAILED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    request.owner = 3;
    assert(!FM_StockSettingsRule(settings, films, &request));
    step = FM_StockSettingsPreview(settings, session, pick);
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    expect(&host, step, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    assert(host.value[HOST_LIVE].processing == 9 && !seen.changes && HostStockSettingsPersistence(&host, HOST_LIVE) == 1);
    request.owner = 4;
    request.active = true;
    request.choice_only = false;
    assert(!FM_StockSettingsRule(settings, films, &request));
    expect(&host, FM_StockSettingsCancelPreview(settings, session),
        FM_SETTING_COMMITTED, FM_SETTING_RESTORED, FM_SETTING_SAVE_NONE);
    assert(host.value[HOST_LIVE].processing == 1 && !seen.changes);
    request.active = false;
    assert(!FM_StockSettingsRule(settings, films, &request));
    expect(&host, FM_StockSettingsBeginPreview(settings, films, &session),
        FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    step = FM_StockSettingsPreview(settings, session, pick);
    assert(HostStockSettingsDispatch(&host));
    request.active = true;
    assert(!FM_StockSettingsRule(settings, films, &request));
    HostStockSettingsNative(&host, films, 9, FM_SETTING_BANK_RECALL, 43);
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    expect(&host, step, FM_SETTING_SUPERSEDED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    expect(&host, FM_StockSettingsCancelPreview(settings, session),
        FM_SETTING_FAILED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    assert(read(&host, films).selected == 9 && seen.last.recall_identity == 43);
    request.active = false;
    assert(!FM_StockSettingsRule(settings, films, &request));

    expect(&host, FM_StockSettingsBeginPreview(settings, films, &session),
        FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    step = FM_StockSettingsPreview(settings, session, selection(&host, films, 1));
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    request.active = true;
    assert(!FM_StockSettingsRule(settings, films, &request));
    HostStockSettingsNative(&host, films, 9, FM_SETTING_MOD_APPLY, 0); /* The hold's replacement. */
    expect(&host, FM_StockSettingsCancelPreview(settings, session),
        FM_SETTING_FAILED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    assert(host.value[HOST_LIVE].processing == 9);
    request.active = false;
    assert(!FM_StockSettingsRule(settings, films, &request));

    expect(&host, FM_StockSettingsBeginPreview(settings, films, &session),
        FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    step = FM_StockSettingsCommitPreview(settings, session, selection(&host, films, 1));
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    expect(&host, step, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_COMMITTED);
}

static void named_lift_scope(void)
{
    struct HostStockSettings host;
    HostStockSettingsInit(&host);
    host.can_lift = true;
    assert(FM_StockSettingsDescribeRef(&host.service, films).lift_rules ==
        FM_SETTING_STOCK_RULE_BIT(FM_SETTING_STOCK_RULE_RAW_COMPATIBILITY));
    host.films[1] = addition("raw-restricted", 9);
    host.films[2] = addition("other-restricted", 10);
    host.films[3] = addition("both-restricted", 11);
    host.film_count = 4;
    struct FM_SettingRuleRequest lift = {.rule = FM_SETTING_LIFT_STOCK_RULE,
        .stock_rule = FM_SETTING_STOCK_RULE_RAW_COMPATIBILITY, .owner = 1, .active = true};
    lift.stock_rule = (enum FM_SettingStockRule)32;
    assert(FM_StockSettingsRule(&host.service, films, &lift) == FM_SETTING_OPERATION_UNSUPPORTED);
    lift.stock_rule = FM_SETTING_STOCK_RULE_RAW_COMPATIBILITY;
    assert(!FM_StockSettingsRule(&host.service, films, &lift));
    struct FM_SettingChoice choice;
    assert(!FM_StockSettingsChoice(&host.service, films, host.revision, 1, &choice) && choice.availability.allowed);
    assert(!FM_StockSettingsChoice(&host.service, films, host.revision, 2, &choice) && !choice.availability.allowed);
    assert(!FM_StockSettingsChoice(&host.service, films, host.revision, 3, &choice) && !choice.availability.allowed);
}

static void applies_and_notices(void)
{
    struct HostStockSettings host;
    struct Notices seen;
    HostStockSettingsInit(&host);
    attach(&host, &seen);
    host.blocked = true;
    refused(apply(&host, films, 2), FM_SETTING_REFUSED, FM_SETTING_PUBLICATION_BLOCKED);
    assert(!host.work.token && host.value[HOST_LIVE].working == 1);
    host.blocked = false;
    refused(apply(&host, films, 7), FM_SETTING_REJECTED, FM_SETTING_INVALID_CHOICE);
    struct FM_SettingRequest pending = apply(&host, films, 1);
    assert(HostStockSettingsDispatch(&host) && !seen.changes);
    refused(apply(&host, films, 2), FM_SETTING_REFUSED, FM_SETTING_BUSY);
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    expect(&host, pending, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_COMMITTED);
    assert(seen.changes == 1 && seen.last.provenance == FM_SETTING_MOD_APPLY && !seen.actions);
    HostStockSettingsNative(&host, films, 1, FM_SETTING_STOCK_USER, 0);
    assert(seen.changes == 2 && seen.last.provenance == FM_SETTING_STOCK_USER);
    assert(!(FM_StockSettingsDescribe(&host.service, films.setting).change_coverage & FM_SETTING_BANK_RESET));
    HostStockSettingsNative(&host, films, 1, FM_SETTING_BANK_RESET, 0);
    assert(seen.changes == 2);
    HostStockSettingsNative(&host, films, 1, FM_SETTING_SHOOTING_RESET, 0);
    assert(seen.restores == 1 && seen.changes == 3 && seen.last.provenance == FM_SETTING_SHOOTING_RESET);
    struct FM_SettingPresentation label = {0};
    strcpy(label.caption.utf8, "New caption");
    assert(!FM_StockSettingsRelabel(&host.service, films, selection(&host, films, 1), &label));
    assert(seen.actions == 1 && seen.changes == 3);

    pending = apply(&host, wb, 2);
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_UNRESOLVED);
    expect(&host, pending, FM_SETTING_FAILED, FM_SETTING_UNRESOLVED, FM_SETTING_SAVE_NONE);
    assert(read(&host, wb).unresolved && read(&host, red).unresolved && read(&host, blue).unresolved);
    refused(apply(&host, red, 2), FM_SETTING_REFUSED, FM_SETTING_GROUP_UNRESOLVED);
    HostStockSettingsNative(&host, red, 2, FM_SETTING_BANK_RECALL, 9);
    assert(!read(&host, red).unresolved && read(&host, blue).unresolved && read(&host, wb).unresolved);
    assert(seen.last.provenance == FM_SETTING_RECOVERY && seen.last.ref.setting == red.setting);
}

static void size_aspect_witness(void)
{
    struct HostStockSettings host;
    HostStockSettingsInit(&host);
    const struct FM_SettingRef size = {FM_SETTING(ImageSize), FM_SETTING_LIVE, 0, 0};
    const struct FM_SettingRef aspect = {FM_SETTING(AspectRatio), FM_SETTING_LIVE, 0, 0};
    struct FM_SettingRequest request = apply(&host, size, 2);
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    expect(&host, request, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_COMMITTED);
    assert(read(&host, size).selected == 2 && read(&host, aspect).selected == 1);
    refused(apply(&host, aspect, 2), FM_SETTING_REJECTED, FM_SETTING_DISALLOWED);
    assert(host.value[HOST_ASPECT].working == 1);

    HostStockSettingsNative(&host, size, 1, FM_SETTING_STOCK_USER, 0);
    request = apply(&host, size, 2);
    HostStockSettingsNative(&host, aspect, 2, FM_SETTING_STOCK_USER, 0);
    assert(!HostStockSettingsDispatch(&host));
    expect(&host, request, FM_SETTING_FAILED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    assert(host.value[HOST_SIZE].working == 1 && read(&host, aspect).selected == 2);

    HostStockSettingsNative(&host, aspect, 1, FM_SETTING_STOCK_USER, 0);
    request = apply(&host, size, 2);
    ++host.shape_revision[1];
    assert(!HostStockSettingsDispatch(&host));
    expect(&host, request, FM_SETTING_FAILED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    assert(host.value[HOST_SIZE].working == 1);

    request = apply(&host, size, 2);
    host.unresolved |= 1u << HOST_ASPECT;
    assert(!HostStockSettingsDispatch(&host));
    expect(&host, request, FM_SETTING_FAILED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    assert(host.value[HOST_SIZE].working == 1);
    HostStockSettingsNative(&host, aspect, 1, FM_SETTING_BANK_RECALL, 1);

    host.defer_save = true;
    request = apply(&host, size, 2);
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_RESTORE_PENDING);
    expect(&host, request, FM_SETTING_PENDING, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    HostStockSettingsComplete(&host, HOST_RESTORED);
    expect(&host, request, FM_SETTING_FAILED, FM_SETTING_RESTORED, FM_SETTING_SAVE_NONE);
    assert(read(&host, size).selected == 1 && read(&host, aspect).selected == 1 &&
        HostStockSettingsPersistence(&host, HOST_SIZE) == 1);
    request = apply(&host, size, 2);
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    expect(&host, request, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_PENDING);
    assert(HostStockSettingsPersistence(&host, HOST_SIZE) == 1 &&
        HostStockSettingsPersistence(&host, HOST_ASPECT) == 1);
    HostStockSettingsFinishSave(&host, true);
    expect(&host, request, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_COMMITTED);
    assert(HostStockSettingsPersistence(&host, HOST_SIZE) == 2 &&
        HostStockSettingsPersistence(&host, HOST_ASPECT) == 1);
    HostStockSettingsNative(&host, size, 1, FM_SETTING_STOCK_USER, 0);
    host.defer_save = false;

    request = apply(&host, size, 2);
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_UNRESOLVED);
    expect(&host, request, FM_SETTING_FAILED, FM_SETTING_UNRESOLVED, FM_SETTING_SAVE_NONE);
    assert(read(&host, size).unresolved && read(&host, aspect).unresolved);
    HostStockSettingsNative(&host, aspect, 1, FM_SETTING_BANK_RECALL, 1);
    assert(read(&host, size).unresolved && !read(&host, aspect).unresolved);
    refused(apply(&host, aspect, 1), FM_SETTING_REFUSED, FM_SETTING_GROUP_UNRESOLVED);
    HostStockSettingsNative(&host, size, 1, FM_SETTING_BANK_RECALL, 1);

    request = apply(&host, size, 2);
    assert(HostStockSettingsDispatch(&host));
    ++host.shape_revision[1];
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    expect(&host, request, FM_SETTING_FAILED, FM_SETTING_UNRESOLVED, FM_SETTING_SAVE_NONE);
    assert(read(&host, size).unresolved && read(&host, aspect).unresolved);

    HostStockSettingsNative(&host, size, 1, FM_SETTING_BANK_RECALL, 2);
    HostStockSettingsNative(&host, aspect, 1, FM_SETTING_BANK_RECALL, 2);
    request = apply(&host, size, 2);
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsNative(&host, aspect, 2, FM_SETTING_BANK_RECALL, 3);
    HostStockSettingsComplete(&host, HOST_RESTORED);
    expect(&host, request, FM_SETTING_FAILED, FM_SETTING_UNRESOLVED, FM_SETTING_SAVE_NONE);
    assert(read(&host, size).unresolved && !read(&host, aspect).unresolved &&
        read(&host, aspect).selected == 2);
}

static void kelvin_shift_witness(void)
{
    struct HostStockSettings host;
    HostStockSettingsInit(&host);
    const struct FM_SettingRef kelvin = {FM_SETTING(WhiteBalanceTemperature), FM_SETTING_LIVE, 0, 0};
    HostStockSettingsNative(&host, red, 2, FM_SETTING_STOCK_USER, 0);
    HostStockSettingsNative(&host, blue, 2, FM_SETTING_STOCK_USER, 0);
    host.defer_save = true;
    struct FM_SettingRequest request = apply(&host, kelvin, 2);
    assert(HostStockSettingsDispatch(&host));
    assert(host.value[HOST_WB_RED].working == 1 && host.value[HOST_WB_BLUE].working == 1);
    assert(read(&host, red).selected == 2 && HostStockSettingsPersistence(&host, HOST_WB_RED) == 2);
    HostStockSettingsComplete(&host, HOST_RESTORE_PENDING);
    expect(&host, request, FM_SETTING_PENDING, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    HostStockSettingsComplete(&host, HOST_RESTORED);
    expect(&host, request, FM_SETTING_FAILED, FM_SETTING_RESTORED, FM_SETTING_SAVE_NONE);
    assert(read(&host, red).selected == 2 && host.value[HOST_WB_RED].processing == 2 &&
        read(&host, blue).selected == 2 && host.value[HOST_WB_BLUE].processing == 2);

    request = apply(&host, kelvin, 2);
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    expect(&host, request, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_PENDING);
    assert(read(&host, red).selected == 1 && read(&host, blue).selected == 1);
    assert(HostStockSettingsPersistence(&host, HOST_WB_RED) == 2 &&
        HostStockSettingsPersistence(&host, HOST_WB_BLUE) == 2);
    HostStockSettingsFinishSave(&host, true);
    expect(&host, request, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_COMMITTED);
    assert(HostStockSettingsPersistence(&host, HOST_WB_RED) == 1 &&
        HostStockSettingsPersistence(&host, HOST_WB_BLUE) == 1);

    request = apply(&host, kelvin, 1);
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsNative(&host, red, 2, FM_SETTING_BANK_RECALL, 9);
    HostStockSettingsComplete(&host, HOST_RESTORE_PENDING);
    expect(&host, request, FM_SETTING_PENDING, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    expect(&host, request, FM_SETTING_FAILED, FM_SETTING_UNRESOLVED, FM_SETTING_SAVE_NONE);
    assert(!read(&host, red).unresolved && read(&host, blue).unresolved && read(&host, kelvin).unresolved);
}

static void extensions_and_context_reads(void)
{
    struct HostStockSettings host;
    struct Notices seen;
    HostStockSettingsInit(&host);
    attach(&host, &seen);
    struct FM_SettingChoice added = addition("sunset", 8), duplicate = addition("legacy-classic", 10);
    struct FM_SettingRead value;
    assert(FM_StockSettingsEnroll(&host.service, films, 1, &added) == FM_SETTING_OPERATION_UNSUPPORTED);
    host.execution = HOST_STARTUP;
    assert(FM_StockSettingsEnroll(&host.service, films, 2, &duplicate) == FM_SETTING_INVALID_CHOICE);
    assert(!FM_StockSettingsEnroll(&host.service, films, 1, &added));
    assert(FM_StockSettingsRead(&host.service, films, FM_SETTING_STARTUP_READ, &value) == FM_SETTING_READ_OK);
    assert(FM_StockSettingsRead(&host.service, films, FM_SETTING_UI_READ, &value) == FM_SETTING_READ_DENIED);
    assert(HostStockSettingsBootChoice(&host, "sunset") && seen.last.provenance == FM_SETTING_BOOT_RESTORE);
    assert(host.value[HOST_LIVE].processing == 8);
    host.execution = HOST_UI;
    struct FM_SettingChoice option;
    assert(!FM_StockSettingsChoice(&host.service, films, read(&host, films).revision, 2, &option));
    assert(option.added && option.extension.live == FM_SETTING_EXTENSION_BESIDE_FIELD &&
        option.extension.durable == FM_SETTING_EXTENSION_SAVED_NAME && !strcmp(option.extension.stand_in, "provia"));

    static const uint32_t pair[2][2] = {{8, 1}, {1, 8}};
    for (size_t i = 0; i < sizeof pair / sizeof *pair; ++i) {
        uint32_t previous = pair[i][0], next = pair[i][1];
        struct FM_SettingRequest request = apply(&host, films, next);
        assert(HostStockSettingsDispatch(&host));
        assert(host.value[HOST_LIVE].processing == next && read(&host, films).selected == previous);
        assert(HostStockSettingsPersistence(&host, HOST_LIVE) == previous);
        HostStockSettingsComplete(&host, HOST_RESTORE_PENDING);
        expect(&host, request, FM_SETTING_PENDING, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
        HostStockSettingsComplete(&host, HOST_RESTORED);
        expect(&host, request, FM_SETTING_FAILED, FM_SETTING_RESTORED, FM_SETTING_SAVE_NONE);
        assert(host.value[HOST_LIVE].processing == previous && HostStockSettingsPersistence(&host, HOST_LIVE) == previous);
        request = apply(&host, films, next);
        assert(HostStockSettingsDispatch(&host));
        HostStockSettingsComplete(&host, HOST_WITNESSED);
        expect(&host, request, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_COMMITTED);
        assert(read(&host, films).selected == next && host.value[HOST_LIVE].processing == next);
    }

    host.execution = HOST_WORK;
    assert(FM_StockSettingsRead(&host.service, films, FM_SETTING_UI_READ, &value) == FM_SETTING_READ_DENIED);
    assert(FM_StockSettingsRead(&host.service, films, FM_SETTING_PUBLISHED_READ, &value) == FM_SETTING_READ_OK);
    assert(value.selected == 8);
    assert(FM_StockSettingsRead(&host.service, iso, FM_SETTING_PUBLISHED_READ, &value) == FM_SETTING_READ_DENIED);
}

static void apply_and_save_have_separate_results(void)
{
    struct HostStockSettings host;
    HostStockSettingsInit(&host);
    host.defer_save = true;
    struct FM_SettingRequest request = apply(&host, films, 2);
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    expect(&host, request, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_PENDING);
    assert(read(&host, films).selected == 2 && HostStockSettingsPersistence(&host, HOST_LIVE) == 1);
    refused(apply(&host, wb, 2), FM_SETTING_REFUSED, FM_SETTING_BUSY);
    expect(&host, request, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_PENDING);
    HostStockSettingsFinishSave(&host, false);
    expect(&host, request, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_FAILED);
    assert(read(&host, films).selected == 2 && HostStockSettingsPersistence(&host, HOST_LIVE) == 1);
    request = apply(&host, films, 2);
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    HostStockSettingsFinishSave(&host, true);
    expect(&host, request, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_COMMITTED);
    assert(HostStockSettingsPersistence(&host, HOST_LIVE) == 2);
}

static uint32_t shared_button_read(void *context, unsigned int index)
{
    struct HostStockSettings *host = context;
    return read(host, index ? fn2 : fn1).selected;
}

static void shared_button_assign(void *context, unsigned int index, uint32_t key)
{
    struct HostStockSettings *host = context;
    struct FM_SettingRequest request = apply(host, index ? fn2 : fn1, key);
    assert(HostStockSettingsDispatch(host));
    HostStockSettingsComplete(host, HOST_WITNESSED);
    expect(host, request, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_COMMITTED);
}

struct SharedPreview {
    struct HostStockSettings *host;
    FM_SettingPreview preview;
    struct FM_SettingRequest step;
};

static uint32_t shared_processing(void *context)
{
    const struct SharedPreview *preview = context;
    return preview->host->value[HOST_LIVE].processing;
}

static void shared_step(void *context, uint32_t key)
{
    struct SharedPreview *preview = context;
    preview->step = FM_StockSettingsPreview(&preview->host->service, preview->preview,
        selection(preview->host, films, key));
    expect(preview->host, preview->step, FM_SETTING_PENDING, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
}

static void shared_witness(void *context)
{
    struct SharedPreview *preview = context;
    if (!preview->step.token) return;
    assert(HostStockSettingsDispatch(preview->host));
    HostStockSettingsComplete(preview->host, HOST_WITNESSED);
    expect(preview->host, preview->step, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    preview->step.token = 0;
}

static void shared_cancel(void *context)
{
    struct SharedPreview *preview = context;
    struct FM_SettingRequest request = FM_StockSettingsCancelPreview(&preview->host->service, preview->preview);
    expect(preview->host, request, FM_SETTING_COMMITTED, FM_SETTING_RESTORED, FM_SETTING_SAVE_NONE);
}

static void shared_native_cases(void)
{
    struct HostStockSettings host;
    HostStockSettingsInit(&host);
    FM_TestStockButtonIsolation(&(struct FM_TestStockButtons){&host, shared_button_read, shared_button_assign}, 2, 2);

    struct SharedPreview preview = {.host = &host};
    struct FM_SettingRequest request = FM_StockSettingsBeginPreview(&host.service, films, &preview.preview);
    expect(&host, request, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
    FM_TestStockPreviewOpenRestore(&(struct FM_TestStockPreview){&preview, shared_processing,
        shared_step, shared_witness, shared_cancel}, 2);
    assert(HostStockSettingsPersistence(&host, HOST_LIVE) == 1);
}

int main(void)
{
    shared_native_cases();
    support_and_lookup();
    instances_and_lifetimes();
    snapshots_and_names();
    saved_identity_rekeys();
    hidden_identity_replacement();
    held_identity_replacement();
    availability_and_preview();
    named_lift_scope();
    applies_and_notices();
    size_aspect_witness();
    kelvin_shift_witness();
    extensions_and_context_reads();
    apply_and_save_have_separate_results();
    return 0;
}
