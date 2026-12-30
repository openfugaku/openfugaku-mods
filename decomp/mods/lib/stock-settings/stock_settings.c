#include "target/fm_stock_settings_provider.h"

#include <string.h>

struct FM_SettingRef FM_StockSettingsIsoAutoRef(const struct FM_StockSetting *setting, enum FM_SettingIsoAutoProfile profile)
{
    return (struct FM_SettingRef){setting, FM_SETTING_ISO_AUTO_PROFILE, (uint32_t)profile, 0};
}

struct FM_SettingRef FM_StockSettingsRecordModeBankRef(const struct FM_StockSetting *setting, enum FM_SettingRecordModeBank bank)
{
    return (struct FM_SettingRef){setting, FM_SETTING_RECORD_MODE_BANK, (uint32_t)bank, 0};
}

struct FM_SettingRef FM_StockSettingsIsoAutoBankRef(const struct FM_StockSetting *setting, enum FM_SettingIsoAutoProfile profile,
    enum FM_SettingRecordModeBank bank)
{
    if (profile < FM_SETTING_ISO_AUTO1 || profile > FM_SETTING_ISO_AUTO3 ||
        bank < FM_SETTING_RECORD_BANK_STANDARD || bank > FM_SETTING_RECORD_BANK_PANORAMA)
        return (struct FM_SettingRef){setting, FM_SETTING_ISO_AUTO_RECORD_BANK, 0, 0};
    return (struct FM_SettingRef){setting, FM_SETTING_ISO_AUTO_RECORD_BANK,
        ((uint32_t)bank - 1) * 3 + (uint32_t)profile, 0};
}

struct FM_SettingRef FM_StockSettingsBankEditRef(const struct FM_StockSetting *setting, uint32_t bank, uint64_t session)
{
    /* UINT32_MAX cannot be represented after reserving target zero. */
    return (struct FM_SettingRef){setting, FM_SETTING_BANK_EDIT, bank + 1u, session};
}

struct FM_SettingRef FM_StockSettingsWhiteBalanceModeRef(const struct FM_StockSetting *setting, enum FM_SettingWhiteBalanceMode mode)
{
    return (struct FM_SettingRef){setting, FM_SETTING_WHITE_BALANCE_MODE, (uint32_t)mode, 0};
}

struct FM_SettingRef FM_StockSettingsBracketRef(const struct FM_StockSetting *setting, enum FM_SettingBracketBank bank,
    enum FM_SettingBracketPosition position)
{
    if (bank < FM_SETTING_BRACKET_BANK_1 || bank > FM_SETTING_BRACKET_BANK_2 ||
        position < FM_SETTING_BRACKET_FIRST || position > FM_SETTING_BRACKET_THIRD)
        return (struct FM_SettingRef){setting, FM_SETTING_BRACKET_BANK, 0, 0};
    return (struct FM_SettingRef){setting, FM_SETTING_BRACKET_BANK, (uint32_t)bank * 3u + (uint32_t)position + 1u, 0};
}

static bool valid_ref(struct FM_SettingRef ref)
{
    if (!ref.setting) return false;
    enum FM_SettingId id = ref.setting->id;
    switch (ref.instance) {
    case FM_SETTING_LIVE:
        return id != FM_Setting_IsoAutoBase && id != FM_Setting_IsoAutoMaximum &&
            id != FM_Setting_IsoAutoMinimumShutter && !ref.target && !ref.session;
    case FM_SETTING_FUNCTION_BUTTON:
    case FM_SETTING_BRACKET_BANK:
        return ref.target && !ref.session;
    case FM_SETTING_BANK_EDIT:
        return ref.target && ref.session;
    case FM_SETTING_ISO_AUTO_PROFILE:
        return (id == FM_Setting_IsoAutoBase || id == FM_Setting_IsoAutoMaximum ||
                id == FM_Setting_IsoAutoMinimumShutter) &&
            ref.target >= FM_SETTING_ISO_AUTO1 && ref.target <= FM_SETTING_ISO_AUTO3 && !ref.session;
    case FM_SETTING_RECORD_MODE_BANK:
        return ((id == FM_Setting_DynamicRange && ref.target <= FM_SETTING_RECORD_BANK_MULTIPLE_EXPOSURE) ||
                (id == FM_Setting_Iso && ref.target <= FM_SETTING_RECORD_BANK_PANORAMA)) &&
            ref.target >= FM_SETTING_RECORD_BANK_STANDARD && !ref.session;
    case FM_SETTING_ISO_AUTO_RECORD_BANK:
        return (id == FM_Setting_IsoAutoBase || id == FM_Setting_IsoAutoMaximum ||
                id == FM_Setting_IsoAutoMinimumShutter) && ref.target >= 1 && ref.target <= 9 && !ref.session;
    case FM_SETTING_WHITE_BALANCE_MODE:
        return (id == FM_Setting_WhiteBalanceRed || id == FM_Setting_WhiteBalanceBlue) &&
            ref.target >= FM_SETTING_WB_AUTO && ref.target <= FM_SETTING_WB_KELVIN && !ref.session;
    }
    return false;
}

bool FM_StockSettingsSameRef(struct FM_SettingRef a, struct FM_SettingRef b)
{
    return a.setting == b.setting && a.instance == b.instance && a.target == b.target && a.session == b.session;
}

struct FM_SettingDescription FM_StockSettingsDescribe(const struct FM_StockSettings *settings,
    const struct FM_StockSetting *setting)
{
    if (!setting) return (struct FM_SettingDescription){0};
    return FM_StockSettings_providerDescribe(settings, setting);
}

struct FM_SettingDescription FM_StockSettingsDescribeRef(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref)
{
    if (!valid_ref(ref)) return (struct FM_SettingDescription){0};
    return FM_StockSettings_providerDescribeRef(settings, ref);
}

enum FM_SettingReadResult FM_StockSettingsRead(const struct FM_StockSettings *settings, struct FM_SettingRef ref,
    enum FM_SettingReadContext context, struct FM_SettingRead *out)
{
    if (!valid_ref(ref))
        return FM_SETTING_READ_INVALID;
    struct FM_SettingDescription desc = FM_StockSettingsDescribeRef(settings, ref);
    if (desc.support[FM_SETTING_READ] != FM_SETTING_SUPPORTED ||
        (context == FM_SETTING_STARTUP_READ && !desc.startup_read) ||
        (context == FM_SETTING_PUBLISHED_READ && !desc.published_read))
        return FM_SETTING_READ_DENIED;
    return FM_StockSettings_providerRead(settings, ref, context, out);
}

static enum FM_SettingReadResult read_choice(const struct FM_StockSettings *settings, const struct FM_SettingRef *ref,
    FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out, bool availability)
{
    if (!valid_ref(*ref))
        return FM_SETTING_READ_INVALID;
    if (FM_StockSettings_providerDescribeRef(settings, *ref).support[FM_SETTING_CHOICES] != FM_SETTING_SUPPORTED)
        return FM_SETTING_READ_DENIED;
    return FM_StockSettings_providerChoice(settings, *ref, revision, index, out, availability);
}

enum FM_SettingReadResult FM_StockSettingsChoice(const struct FM_StockSettings *settings, struct FM_SettingRef ref,
    FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out)
{
    return read_choice(settings, &ref, revision, index, out, true);
}

enum FM_SettingReadResult FM_StockSettingsChoiceValue(const struct FM_StockSettings *settings, struct FM_SettingRef ref,
    FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out)
{
    return read_choice(settings, &ref, revision, index, out, false);
}

bool FM_StockSettingsAvailable(const struct FM_StockSettings *settings, struct FM_SettingRef ref)
{
    if (!valid_ref(ref))
        return false;
    struct FM_SettingRead read;
    return FM_StockSettingsRead(settings, ref, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.availability.allowed && !read.unresolved;
}

int FM_StockSettingsNativeAvailability(const struct FM_StockSettings *settings, unsigned int setting,
    uint32_t key)
{
    return settings ? FM_StockSettings_providerNativeAvailability(settings, setting, key) : -1;
}

static uint64_t distance(struct FM_SettingValue a, struct FM_SettingValue b, enum FM_SettingLookup mode)
{
    if (a.form != b.form)
        return UINT64_MAX;
    switch (a.form) {
    case FM_SETTING_NAME:
        return a.name && b.name && !strcmp(a.name, b.name) ? 0 : UINT64_MAX;
    case FM_SETTING_FILM_NAME:
        return a.film && b.film && !strcmp(a.film, b.film) ? 0 : UINT64_MAX;
    default: {
        int64_t delta = (int64_t)a.number - b.number;
        return mode == FM_SETTING_EXACT && delta ? UINT64_MAX : (uint64_t)(delta < 0 ? -delta : delta);
    }
    }
}

/* Cross-products are 96-bit; compare their high and low limbs. */
static int compare_fraction(uint64_t a, uint32_t b, uint64_t c, uint32_t d)
{
    uint64_t left_low = (uint64_t)(uint32_t)a * d;
    uint64_t right_low = (uint64_t)(uint32_t)c * b;
    uint64_t left_high = (a >> 32) * d + (left_low >> 32);
    uint64_t right_high = (c >> 32) * b + (right_low >> 32);
    if (left_high != right_high) return left_high < right_high ? -1 : 1;
    if ((uint32_t)left_low != (uint32_t)right_low)
        return (uint32_t)left_low < (uint32_t)right_low ? -1 : 1;
    return 0;
}

static bool valid_fraction(struct FM_SettingValue value)
{
    uint32_t a = value.fraction.numerator, b = value.fraction.denominator;
    if (!a || !b) return false;
    if (value.form != FM_SETTING_ASPECT_RATIO) return true;
    while (b) { uint32_t remainder = a % b; a = b; b = remainder; }
    return a == 1;
}

static bool named(const struct FM_SettingChoice *choice, const char *name);

bool FM_StockSettingsFindValue(const struct FM_StockSettings *settings, struct FM_SettingRef ref,
    FM_SettingRevision revision, struct FM_SettingValue value, enum FM_SettingLookup mode, struct FM_SettingSelection *out)
{
    struct FM_SettingRead read;
    if ((unsigned int)value.form >= FM_SETTING_VALUE_FORM_COUNT ||
        (mode != FM_SETTING_EXACT && mode != FM_SETTING_NEAREST))
        return false;
    if (mode == FM_SETTING_NEAREST &&
        !(FM_StockSettingsDescribeRef(settings, ref).ordered_forms & FM_SETTING_VALUE_FORM(value.form)))
        return false;
    bool fraction = value.form == FM_SETTING_SHUTTER_SECONDS || value.form == FM_SETTING_ASPECT_RATIO;
    if (fraction && (!valid_fraction(value) ||
        (value.form == FM_SETTING_ASPECT_RATIO && mode == FM_SETTING_NEAREST)))
        return false;
    if (mode == FM_SETTING_NEAREST &&
        (value.form == FM_SETTING_NAME || value.form == FM_SETTING_FILM_NAME))
        return false;
    uint64_t best = UINT64_MAX;
    uint32_t key = 0;
    bool name_match = false, fraction_match = false;
    uint64_t best_numerator = 0;
    uint32_t best_denominator = 1;
    if (FM_StockSettingsRead(settings, ref, FM_SETTING_UI_READ, &read) != FM_SETTING_READ_OK || read.revision != revision)
        return false;
    for (size_t index = 0; index < read.choice_count; ++index) {
        struct FM_SettingChoice choice;
        if (FM_StockSettingsChoice(settings, ref, revision, index, &choice) != FM_SETTING_READ_OK)
            return false;
        if (fraction) {
            if (choice.value.form != value.form || !valid_fraction(choice.value)) continue;
            uint64_t left = (uint64_t)choice.value.fraction.numerator * value.fraction.denominator;
            uint64_t right = (uint64_t)value.fraction.numerator * choice.value.fraction.denominator;
            uint64_t difference = left > right ? left - right : right - left;
            if (mode == FM_SETTING_EXACT && difference) continue;
            if (!fraction_match || compare_fraction(difference, choice.value.fraction.denominator,
                                                     best_numerator, best_denominator) < 0) {
                fraction_match = true;
                best_numerator = difference;
                best_denominator = choice.value.fraction.denominator;
                key = choice.key;
            }
            continue;
        }
        uint64_t delta = distance(choice.value, value, mode);
        if ((value.form == FM_SETTING_NAME || value.form == FM_SETTING_FILM_NAME) &&
            choice.value.form == value.form) {
            const char *name = value.form == FM_SETTING_NAME ? value.name : value.film;
            if (name && named(&choice, name)) delta = 0;
            if (delta == 0) {
                if (name_match) return false;
                name_match = true;
            }
        }
        if (delta < best) {
            best = delta;
            key = choice.key;
        }
    }
    if (fraction ? !fraction_match : best == UINT64_MAX)
        return false;
    *out = (struct FM_SettingSelection){key, revision};
    return true;
}

static bool named(const struct FM_SettingChoice *choice, const char *name)
{
    if (choice->saved_name && !strcmp(choice->saved_name, name))
        return true;
    for (size_t alias = 0; alias < choice->alias_count; ++alias)
        if (!strcmp(choice->aliases[alias], name))
            return true;
    return false;
}

static bool find_name(const struct FM_StockSettings *settings, const struct FM_SettingRef *ref,
    const struct FM_SettingRead *read, const char *name, struct FM_SettingSelection *out)
{
    bool matched = false;
    uint32_t key = 0;
    for (size_t index = 0; index < read->choice_count; ++index) {
        struct FM_SettingChoice choice;
        if (read_choice(settings, ref, read->revision, index, &choice, true) != FM_SETTING_READ_OK)
            return false;
        if (!named(&choice, name))
            continue;
        if (matched)
            return false;
        matched = true;
        key = choice.key;
    }
    if (matched)
        *out = (struct FM_SettingSelection){key, read->revision};
    return matched;
}

bool FM_StockSettingsFindName(const struct FM_StockSettings *settings, struct FM_SettingRef ref,
    FM_SettingRevision revision, const char *name, struct FM_SettingSelection *out)
{
    struct FM_SettingRead read;
    return name && FM_StockSettingsRead(settings, ref, FM_SETTING_UI_READ, &read) == FM_SETTING_READ_OK &&
        read.revision == revision && find_name(settings, &ref, &read, name, out);
}

/* Restoring a preference checks identity even when the current mode forbids live use. */
static enum FM_SettingReason check_selection(const struct FM_StockSettings *settings,
    const struct FM_SettingRef *ref, const struct FM_SettingSelection *want, struct FM_SettingChoice *out,
    bool restore)
{
    struct FM_SettingRead read;
    enum FM_SettingReadResult status = FM_StockSettingsRead(settings, *ref, FM_SETTING_UI_READ, &read);
    if (status != FM_SETTING_READ_OK)
        return restore || status == FM_SETTING_READ_DENIED ? FM_SETTING_OPERATION_UNSUPPORTED : FM_SETTING_INVALID_REFERENCE;
    if (read.unresolved)
        return FM_SETTING_GROUP_UNRESOLVED;
    if (read.revision != want->revision)
        return FM_SETTING_STALE_REVISION;
    if (!restore && !read.availability.allowed)
        return FM_SETTING_DISALLOWED;
    for (size_t index = 0; index < read.choice_count; ++index) {
        if (read_choice(settings, ref, want->revision, index, out, true) != FM_SETTING_READ_OK)
            return FM_SETTING_STALE_REVISION;
        if (out->key == want->key)
            return restore || out->availability.allowed ? FM_SETTING_REASON_NONE : FM_SETTING_DISALLOWED;
    }
    return FM_SETTING_INVALID_CHOICE;
}

enum FM_SettingReason FM_StockSettingsCheckSelection(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref, struct FM_SettingSelection want, struct FM_SettingChoice *out)
{
    return check_selection(settings, &ref, &want, out, false);
}

static enum FM_SettingReason check_request(const struct FM_StockSettings *settings, const struct FM_SettingRef *ref,
    const struct FM_SettingSelection *selection, enum FM_SettingOperation operation)
{
    struct FM_SettingChoice choice;
    if (!valid_ref(*ref))
        return FM_SETTING_INVALID_REFERENCE;
    if (FM_StockSettings_providerDescribeRef(settings, *ref).support[operation] != FM_SETTING_SUPPORTED)
        return FM_SETTING_OPERATION_UNSUPPORTED;
    return check_selection(settings, ref, selection, &choice, operation == FM_SETTING_RESTORE_PREFERENCE);
}

static struct FM_SettingRequest declined(enum FM_SettingReason reason)
{
    return (struct FM_SettingRequest){
        reason == FM_SETTING_GROUP_UNRESOLVED ? FM_SETTING_REFUSED : FM_SETTING_REJECTED, reason, 0};
}

struct FM_SettingRequest FM_StockSettingsApply(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    struct FM_SettingSelection selection)
{
    enum FM_SettingReason reason = check_request(settings, &ref, &selection, FM_SETTING_APPLY);
    if (reason != FM_SETTING_REASON_NONE) return declined(reason);
    return FM_StockSettings_providerApply(settings, ref, selection);
}

struct FM_SettingRequest FM_StockSettingsRestorePreference(struct FM_StockSettings *settings,
    struct FM_SettingRef ref, struct FM_SettingSelection selection)
{
    enum FM_SettingReason reason = check_request(settings, &ref, &selection, FM_SETTING_RESTORE_PREFERENCE);
    if (reason != FM_SETTING_REASON_NONE) return declined(reason);
    return FM_StockSettings_providerRestorePreference(settings, ref, selection);
}

bool FM_StockSettingsOutcome(const struct FM_StockSettings *settings, FM_SettingToken token, struct FM_SettingOutcome *out)
{
    return token && FM_StockSettings_providerOutcome(settings, token, out);
}

enum FM_SettingSyncResult FM_StockSettingsCommitName(struct FM_StockSettings *settings,
    const struct FM_StockSetting *setting, const char *name)
{
    const struct FM_SettingRef ref = {.setting = setting, .instance = FM_SETTING_LIVE};
    struct FM_SettingRead read;
    struct FM_SettingSelection selection;
    struct FM_SettingRequest request;
    struct FM_SettingOutcome outcome;
    if (!settings || !name || FM_StockSettingsRead(settings, ref, FM_SETTING_UI_READ, &read) != FM_SETTING_READ_OK ||
        !find_name(settings, &ref, &read, name, &selection))
        return FM_SETTING_SYNC_FAILED;
    request = FM_StockSettingsApply(settings, ref, selection);
    if (request.admission == FM_SETTING_REFUSED && request.reason == FM_SETTING_BUSY)
        return FM_SETTING_SYNC_BUSY;
    if (request.admission != FM_SETTING_ACCEPTED || !FM_StockSettingsOutcome(settings, request.token, &outcome) ||
        outcome.completion != FM_SETTING_COMMITTED)
        return FM_SETTING_SYNC_FAILED;
    return FM_SETTING_SYNC_COMMITTED;
}

struct FM_SettingRequest FM_StockSettingsBeginPreview(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    FM_SettingPreview *session)
{
    if (!valid_ref(ref))
        return (struct FM_SettingRequest){FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE, 0};
    if (FM_StockSettingsDescribeRef(settings, ref).support[FM_SETTING_PREVIEW] != FM_SETTING_SUPPORTED)
        return declined(FM_SETTING_OPERATION_UNSUPPORTED);
    return FM_StockSettings_providerBeginPreview(settings, ref, session);
}

struct FM_SettingRequest FM_StockSettingsPreview(struct FM_StockSettings *settings, FM_SettingPreview session,
    struct FM_SettingSelection selection)
{
    return FM_StockSettings_providerPreview(settings, session, selection, false);
}

struct FM_SettingRequest FM_StockSettingsCommitPreview(struct FM_StockSettings *settings, FM_SettingPreview session,
    struct FM_SettingSelection selection)
{
    return FM_StockSettings_providerPreview(settings, session, selection, true);
}

struct FM_SettingRequest FM_StockSettingsCancelPreview(struct FM_StockSettings *settings, FM_SettingPreview session)
{
    return FM_StockSettings_providerCancelPreview(settings, session);
}

enum FM_SettingReason FM_StockSettingsRule(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    const struct FM_SettingRuleRequest *request)
{
    if (!valid_ref(ref) || !request || !request->owner)
        return FM_SETTING_INVALID_REFERENCE;
    enum FM_SettingOperation operation;
    switch (request->rule) {
    case FM_SETTING_HIDE: operation = FM_SETTING_HIDE_CHOICES; break;
    case FM_SETTING_HOLD_DISALLOWED: operation = FM_SETTING_HOLD; break;
    case FM_SETTING_LIFT_STOCK_RULE: operation = FM_SETTING_LIFT; break;
    default: return FM_SETTING_OPERATION_UNSUPPORTED;
    }
    struct FM_SettingDescription description = FM_StockSettingsDescribeRef(settings, ref);
    if (description.support[operation] != FM_SETTING_SUPPORTED)
        return FM_SETTING_OPERATION_UNSUPPORTED;
    if (request->rule == FM_SETTING_LIFT_STOCK_RULE &&
        (request->stock_rule <= FM_SETTING_STOCK_RULE_NONE || (unsigned int)request->stock_rule >= 32 ||
         !(description.lift_rules & FM_SETTING_STOCK_RULE_BIT(request->stock_rule))))
        return FM_SETTING_OPERATION_UNSUPPORTED;
    return FM_StockSettings_providerRule(settings, ref, request);
}

enum FM_SettingReason FM_StockSettingsRelabel(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    struct FM_SettingSelection selection, const struct FM_SettingPresentation *presentation)
{
    if (!valid_ref(ref) || !presentation)
        return FM_SETTING_INVALID_REFERENCE;
    return FM_StockSettingsDescribeRef(settings, ref).support[FM_SETTING_RELABEL_CHOICES] == FM_SETTING_SUPPORTED
        ? FM_StockSettings_providerRelabel(settings, ref, selection, presentation) : FM_SETTING_OPERATION_UNSUPPORTED;
}

enum FM_SettingReason FM_StockSettingsEnroll(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    FM_SettingOwner owner, const struct FM_SettingChoice *choice)
{
    if (!valid_ref(ref) || !owner || !choice)
        return FM_SETTING_INVALID_REFERENCE;
    return FM_StockSettingsDescribeRef(settings, ref).support[FM_SETTING_EXTEND] == FM_SETTING_SUPPORTED
        ? FM_StockSettings_providerEnroll(settings, ref, owner, choice) : FM_SETTING_OPERATION_UNSUPPORTED;
}

bool FM_StockSettingsObserve(struct FM_StockSettings *settings, const struct FM_SettingObserver *observer)
{
    return FM_StockSettings_providerObserve(settings, observer);
}

void FM_StockSettingsPresenterShows(struct FM_StockSettings *settings, struct FM_SettingRef ref, uint32_t key)
{
    if (settings && valid_ref(ref))
        FM_StockSettings_providerPresenterShows(settings, ref, key);
}
void FM_StockSettingsPresenterList(struct FM_StockSettings *settings, struct FM_SettingRef ref, bool open)
{
    if (settings && valid_ref(ref))
        FM_StockSettings_providerPresenterList(settings, ref, open);
}
bool FM_StockSettingsPresenterResumed(const struct FM_StockSettings *settings, struct FM_SettingRef ref)
{
    return settings && valid_ref(ref) && FM_StockSettings_providerPresenterResumed(settings, ref);
}
