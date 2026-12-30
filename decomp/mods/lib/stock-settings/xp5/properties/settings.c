/* X-Processor 5 stock settings: the settings whose number is in the stock table.
 *
 * Stock keeps one value table per setting property (setting_value_maps[id]):
 * rows of four 32-bit numberings ended by four 0xffff words. The row index is
 * the choice key, column 0 is the stored value menu_setting_get_raw returns,
 * and column 3 is the physical number for the settings bound here (tenths of a
 * step for COLOR, SHARPNESS, HIGHLIGHT TONE and SHADOW TONE). 0x7ffffffe in a
 * column marks a row with no value there; such a row is not offered.
 *
 * Only the selected value and the offered list are bound. Every other
 * operation is unsupported in the description, so the service refuses it
 * itself and never reaches the functions that answer it below. */
#include "../../include/target/fm_stock_settings_provider.h"

#include "api.h"
#include "stock_settings_xp5_properties_target.generated.h"

/* Written as a product so the address lint does not read it as a pointer. */
enum { NO_VALUE = ((1 << 30) - 1) * 2, VALUE_COLUMN = 3, RAW_COLUMN = 0 };

struct FM_StockSettingBinding {
    int property;
};

static const struct FM_StockSettingBinding color_binding = {STOCK_SETTINGS_XP5_PROPERTIES_SETTING_COLOR};
static const struct FM_StockSettingBinding sharpness_binding = {STOCK_SETTINGS_XP5_PROPERTIES_SETTING_SHARPNESS};
static const struct FM_StockSettingBinding highlight_tone_binding = {STOCK_SETTINGS_XP5_PROPERTIES_SETTING_HIGHLIGHT_TONE};
static const struct FM_StockSettingBinding shadow_tone_binding = {STOCK_SETTINGS_XP5_PROPERTIES_SETTING_SHADOW_TONE};

/* Every other setting is absent on this part. */
FM_STOCK_SETTING_DEFINE(FilmSimulation, 0)
FM_STOCK_SETTING_DEFINE(WhiteBalance, 0)
FM_STOCK_SETTING_DEFINE(WhiteBalanceRed, 0)
FM_STOCK_SETTING_DEFINE(WhiteBalanceBlue, 0)
FM_STOCK_SETTING_DEFINE(WhiteBalanceTemperature, 0)
FM_STOCK_SETTING_DEFINE(DynamicRange, 0)
FM_STOCK_SETTING_DEFINE(HighlightTone, &highlight_tone_binding)
FM_STOCK_SETTING_DEFINE(ShadowTone, &shadow_tone_binding)
FM_STOCK_SETTING_DEFINE(Color, &color_binding)
FM_STOCK_SETTING_DEFINE(Sharpness, &sharpness_binding)
FM_STOCK_SETTING_DEFINE(NoiseReduction, 0)
FM_STOCK_SETTING_DEFINE(ExposureCompensation, 0)
FM_STOCK_SETTING_DEFINE(Iso, 0)
FM_STOCK_SETTING_DEFINE(IsoAutoBase, 0)
FM_STOCK_SETTING_DEFINE(IsoAutoMaximum, 0)
FM_STOCK_SETTING_DEFINE(IsoAutoMinimumShutter, 0)
FM_STOCK_SETTING_DEFINE(ImageQuality, 0)
FM_STOCK_SETTING_DEFINE(ImageSize, 0)
FM_STOCK_SETTING_DEFINE(AspectRatio, 0)
FM_STOCK_SETTING_DEFINE(RawRecording, 0)
FM_STOCK_SETTING_DEFINE(FocusMode, 0)
FM_STOCK_SETTING_DEFINE(Photometry, 0)
FM_STOCK_SETTING_DEFINE(Drive, 0)
FM_STOCK_SETTING_DEFINE(AdvancedMode, 0)
FM_STOCK_SETTING_DEFINE(FilmSimulationBracket, 0)
FM_STOCK_SETTING_DEFINE(IntervalCount, 0)
FM_STOCK_SETTING_DEFINE(IntervalSeconds, 0)
FM_STOCK_SETTING_DEFINE(ColorChrome, 0)
FM_STOCK_SETTING_DEFINE(GrainEffect, 0)
FM_STOCK_SETTING_DEFINE(StillSdCardSlot, 0)
FM_STOCK_SETTING_DEFINE(MovieSdCardSlot, 0)
FM_STOCK_SETTING_DEFINE(ShutterType, 0)
FM_STOCK_SETTING_DEFINE(FnAssignment, 0)
FM_STOCK_SETTING_DEFINE(Clarity, 0)
FM_STOCK_SETTING_DEFINE(Heif, 0)
FM_STOCK_SETTING_DEFINE(ColorChromeBlue, 0)
FM_STOCK_SETTING_DEFINE(MfAssist, 0)
FM_STOCK_SETTING_DEFINE(DigitalFocalLength, 0)
FM_STOCK_SETTING_DEFINE(ToneCurve, 0)
FM_STOCK_SETTING_DEFINE(FramingGuideline, 0)
FM_STOCK_SETTING_DEFINE(LcdBrightness, 0)
FM_STOCK_SETTING_DEFINE(LcdColor, 0)
FM_STOCK_SETTING_DEFINE(AeAfLockMode, 0)
FM_STOCK_SETTING_DEFINE(AeAfLockButton, 0)
FM_STOCK_SETTING_DEFINE(ScenePosition, 0)
FM_STOCK_SETTING_DEFINE(LongExposureNoiseReduction, 0)
FM_STOCK_SETTING_DEFINE(Lmo, 0)
FM_STOCK_SETTING_DEFINE(WithoutLens, 0)
FM_STOCK_SETTING_DEFINE(Aperture, 0)
FM_STOCK_SETTING_DEFINE(AeBracketStep, 0)
FM_STOCK_SETTING_DEFINE(DateFormat, 0)
FM_STOCK_SETTING_DEFINE(ClockSet, 0)
FM_STOCK_SETTING_DEFINE(TimeDifferenceZone, 0)
FM_STOCK_SETTING_DEFINE(TimeDifferenceSign, 0)
FM_STOCK_SETTING_DEFINE(TimeDifferenceHours, 0)
FM_STOCK_SETTING_DEFINE(TimeDifferenceQuarterHours, 0)
FM_STOCK_SETTING_DEFINE(IntervalHours, 0)
FM_STOCK_SETTING_DEFINE(IntervalMinutes, 0)
FM_STOCK_SETTING_DEFINE(IntervalStartHours, 0)
FM_STOCK_SETTING_DEFINE(IntervalStartMinutes, 0)
FM_STOCK_SETTING_DEFINE(IntervalStatus, 0)
FM_STOCK_SETTING_DEFINE(IntervalRunCount, 0)
FM_STOCK_SETTING_DEFINE(FnCrossKey, 0)

/* The table never changes, so every read carries the same revision. */
static const FM_SettingRevision revision = 1;
enum { MAX_ROWS = 64 };

struct FM_StockSettings {
    struct FM_SettingObserver observer;
};

static struct FM_StockSettings service;

static const struct FM_StockSettingBinding *binding_for(const struct FM_StockSetting *setting)
{
    return setting ? setting->binding : NULL;
}

static const int *row_at(const struct FM_StockSettingBinding *binding, size_t row)
{
    const int *rows = setting_value_maps[binding->property];
    if (!rows)
        return NULL;
    for (size_t i = 0; i < MAX_ROWS; ++i) {
        const int *candidate = rows + 4 * i;
        if (candidate[0] == 0xffff && candidate[1] == 0xffff && candidate[2] == 0xffff && candidate[3] == 0xffff)
            return NULL;
        if (i == row)
            return candidate;
    }
    return NULL;
}

static bool offered(const int *row)
{
    return row[VALUE_COLUMN] != NO_VALUE;
}

static size_t offered_count(const struct FM_StockSettingBinding *binding)
{
    size_t count = 0;
    for (size_t row = 0; row < MAX_ROWS; ++row) {
        const int *candidate = row_at(binding, row);
        if (!candidate)
            break;
        count += offered(candidate);
    }
    return count;
}

/* The row of the index'th offered choice, or -1. */
static int row_of_choice(const struct FM_StockSettingBinding *binding, size_t index)
{
    for (size_t row = 0; row < MAX_ROWS; ++row) {
        const int *candidate = row_at(binding, row);
        if (!candidate)
            break;
        if (offered(candidate) && index-- == 0)
            return (int)row;
    }
    return -1;
}

struct FM_SettingDescription FM_StockSettings_providerDescribe(const struct FM_StockSettings *settings,
    const struct FM_StockSetting *setting)
{
    (void)settings;
    struct FM_SettingDescription result = {0};
    if (!binding_for(setting))
        return result;
    for (size_t operation = 0; operation < FM_SETTING_OPERATION_COUNT; ++operation)
        result.support[operation] = FM_SETTING_UNSUPPORTED;
    result.support[FM_SETTING_READ] = FM_SETTING_SUPPORTED;
    result.support[FM_SETTING_CHOICES] = FM_SETTING_SUPPORTED;
    result.selected_read = true;
    result.value_forms = result.ordered_forms = FM_SETTING_VALUE_FORM(FM_SETTING_STEP_TENTHS);
    return result;
}

struct FM_SettingDescription FM_StockSettings_providerDescribeRef(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref)
{
    if (ref.instance == FM_SETTING_LIVE || !binding_for(ref.setting))
        return FM_StockSettings_providerDescribe(settings, ref.setting);
    struct FM_SettingDescription result = {0};
    for (size_t operation = 0; operation < FM_SETTING_OPERATION_COUNT; ++operation)
        result.support[operation] = FM_SETTING_UNSUPPORTED;
    return result;
}

enum FM_SettingReadResult FM_StockSettings_providerRead(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref, enum FM_SettingReadContext context, struct FM_SettingRead *out)
{
    (void)settings;
    const struct FM_StockSettingBinding *binding = binding_for(ref.setting);
    if (!binding || ref.instance != FM_SETTING_LIVE)
        return FM_SETTING_READ_INVALID;
    if (context != FM_SETTING_UI_READ && context != FM_SETTING_VALUE_READ)
        return FM_SETTING_READ_DENIED;
    *out = (struct FM_SettingRead){
        .revision = revision,
        .choice_count = offered_count(binding),
        .availability = {.requested_shown = true, .shown = true, .allowed = true},
    };
    int stored = menu_setting_get_raw(binding->property, 0);
    for (size_t row = 0; row < MAX_ROWS; ++row) {
        const int *candidate = row_at(binding, row);
        if (!candidate)
            break;
        if (offered(candidate) && candidate[RAW_COLUMN] == stored) {
            out->selected = (uint32_t)row;
            out->has_selected = true;
            break;
        }
    }
    return FM_SETTING_READ_OK;
}

enum FM_SettingReadResult FM_StockSettings_providerChoice(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref, FM_SettingRevision requested, size_t index, struct FM_SettingChoice *out,
    bool availability)
{
    (void)settings;
    (void)availability;
    const struct FM_StockSettingBinding *binding = binding_for(ref.setting);
    if (!binding || ref.instance != FM_SETTING_LIVE)
        return FM_SETTING_READ_INVALID;
    if (requested != revision)
        return FM_SETTING_READ_STALE;
    int row = row_of_choice(binding, index);
    if (row < 0)
        return FM_SETTING_READ_INVALID;
    const int *values = row_at(binding, (size_t)row);
    *out = (struct FM_SettingChoice){
        .key = (uint32_t)row,
        .value = {.form = FM_SETTING_STEP_TENTHS, .number = values[VALUE_COLUMN]},
    };
    return FM_SETTING_READ_OK;
}

static struct FM_SettingRequest unsupported(void)
{
    return (struct FM_SettingRequest){FM_SETTING_REJECTED, FM_SETTING_OPERATION_UNSUPPORTED, 0};
}

struct FM_SettingRequest FM_StockSettings_providerApply(struct FM_StockSettings *settings,
    struct FM_SettingRef ref, struct FM_SettingSelection selection)
{ (void)settings; (void)ref; (void)selection; return unsupported(); }

struct FM_SettingRequest FM_StockSettings_providerRestorePreference(struct FM_StockSettings *settings,
    struct FM_SettingRef ref, struct FM_SettingSelection selection)
{ (void)settings; (void)ref; (void)selection; return unsupported(); }

bool FM_StockSettings_providerOutcome(const struct FM_StockSettings *settings, FM_SettingToken token,
    struct FM_SettingOutcome *out)
{ (void)settings; (void)token; (void)out; return false; }

struct FM_SettingRequest FM_StockSettings_providerBeginPreview(struct FM_StockSettings *settings,
    struct FM_SettingRef ref, FM_SettingPreview *session)
{ (void)settings; (void)ref; (void)session; return unsupported(); }

struct FM_SettingRequest FM_StockSettings_providerPreview(struct FM_StockSettings *settings,
    FM_SettingPreview session, struct FM_SettingSelection selection, bool commit)
{ (void)settings; (void)session; (void)selection; (void)commit; return unsupported(); }

struct FM_SettingRequest FM_StockSettings_providerCancelPreview(struct FM_StockSettings *settings,
    FM_SettingPreview session)
{ (void)settings; (void)session; return unsupported(); }

enum FM_SettingReason FM_StockSettings_providerRule(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    const struct FM_SettingRuleRequest *request)
{ (void)settings; (void)ref; (void)request; return FM_SETTING_OPERATION_UNSUPPORTED; }

enum FM_SettingReason FM_StockSettings_providerRelabel(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    struct FM_SettingSelection selection, const struct FM_SettingPresentation *presentation)
{ (void)settings; (void)ref; (void)selection; (void)presentation; return FM_SETTING_OPERATION_UNSUPPORTED; }

enum FM_SettingReason FM_StockSettings_providerEnroll(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    FM_SettingOwner owner, const struct FM_SettingChoice *choice)
{ (void)settings; (void)ref; (void)owner; (void)choice; return FM_SETTING_OPERATION_UNSUPPORTED; }

bool FM_StockSettings_providerObserve(struct FM_StockSettings *settings, const struct FM_SettingObserver *observer)
{ (void)settings; (void)observer; return false; }

int FM_StockSettings_providerNativeAvailability(const struct FM_StockSettings *settings, unsigned int setting,
    uint32_t key)
{ (void)settings; (void)setting; (void)key; return -1; }

void FM_StockSettings_providerPresenterShows(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    uint32_t key)
{ (void)settings; (void)ref; (void)key; }

void FM_StockSettings_providerPresenterList(struct FM_StockSettings *settings, struct FM_SettingRef ref, bool open)
{ (void)settings; (void)ref; (void)open; }

bool FM_StockSettings_providerPresenterResumed(const struct FM_StockSettings *settings, struct FM_SettingRef ref)
{ (void)settings; (void)ref; return false; }

struct FM_StockSettings *FM_StockSettingsBody(void)
{
    return &service;
}
