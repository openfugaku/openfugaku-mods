#ifndef FM_STOCK_SETTINGS_H
#define FM_STOCK_SETTINGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct FM_StockSettings;

/* Every neutral setting, in the order of its number. */
#define FM_STOCK_SETTINGS(X) \
    X(FilmSimulation) X(WhiteBalance) X(WhiteBalanceRed) X(WhiteBalanceBlue) X(WhiteBalanceTemperature) \
    X(DynamicRange) X(HighlightTone) X(ShadowTone) X(Color) X(Sharpness) X(NoiseReduction) \
    X(ExposureCompensation) X(Iso) X(IsoAutoBase) X(IsoAutoMaximum) X(IsoAutoMinimumShutter) X(ImageQuality) \
    X(ImageSize) X(AspectRatio) X(RawRecording) X(FocusMode) X(Photometry) X(Drive) X(AdvancedMode) \
    X(FilmSimulationBracket) X(IntervalCount) X(IntervalSeconds) X(ColorChrome) X(GrainEffect) \
    X(StillSdCardSlot) X(MovieSdCardSlot) X(ShutterType) X(FnAssignment) X(Clarity) X(Heif) X(ColorChromeBlue) \
    X(MfAssist) X(DigitalFocalLength) X(ToneCurve) X(FramingGuideline) X(LcdBrightness) X(LcdColor) \
    X(AeAfLockMode) X(AeAfLockButton) X(ScenePosition) X(LongExposureNoiseReduction) X(Lmo) X(WithoutLens) \
    X(Aperture) X(AeBracketStep) X(DateFormat) X(ClockSet) X(TimeDifferenceZone) X(TimeDifferenceSign) \
    X(TimeDifferenceHours) X(TimeDifferenceQuarterHours) X(IntervalHours) X(IntervalMinutes) \
    X(IntervalStartHours) X(IntervalStartMinutes) X(IntervalStatus) X(IntervalRunCount) X(FnCrossKey) \
    X(EvfBrightness)

#define FM_STOCK_SETTING_NUMBER(name) FM_Setting_##name,
/* Obtain the stock settings provider on its UI task, where available. */
struct FM_StockSettings *FM_StockSettingsCamera(void);
/* Optional feature's grouped hidden-key bitmap. Called on the UI task. */
uint32_t FM_StockFilmHiddenKeys(void);

enum FM_SettingId {
    FM_Setting_None,
    FM_STOCK_SETTINGS(FM_STOCK_SETTING_NUMBER)
    FM_Setting_Count,
};
#undef FM_STOCK_SETTING_NUMBER

/* A setting as the body's implementation binds it. A reference names the
 * setting by this symbol, so an image links only the settings its callers
 * name. The number identifies the setting where no symbol can: in saved
 * data and in lists of changed settings. */
struct FM_StockSettingBinding;
struct FM_StockSetting {
    enum FM_SettingId id;
    const struct FM_StockSettingBinding *binding; /* The implementation's; null when the body lacks it. */
};
#define FM_STOCK_SETTING_EXTERN(name) extern const struct FM_StockSetting FM_StockSetting_##name;
FM_STOCK_SETTINGS(FM_STOCK_SETTING_EXTERN)
#undef FM_STOCK_SETTING_EXTERN
#define FM_SETTING(name) (&FM_StockSetting_##name)
/* An implementation defines every setting with this. */
#define FM_STOCK_SETTING_DEFINE(name, binding_) \
    const struct FM_StockSetting FM_StockSetting_##name = {FM_Setting_##name, binding_};

enum FM_SettingInstance {
    FM_SETTING_LIVE,
    FM_SETTING_FUNCTION_BUTTON,
    FM_SETTING_BRACKET_BANK,
    FM_SETTING_BANK_EDIT,
    FM_SETTING_ISO_AUTO_PROFILE,
    FM_SETTING_RECORD_MODE_BANK,
    FM_SETTING_ISO_AUTO_RECORD_BANK,
    FM_SETTING_WHITE_BALANCE_MODE,
};

enum FM_SettingRecordModeBank {
    FM_SETTING_RECORD_BANK_STANDARD = 1,
    FM_SETTING_RECORD_BANK_MULTIPLE_EXPOSURE,
    FM_SETTING_RECORD_BANK_PANORAMA,
};

struct FM_SettingRef {
    const struct FM_StockSetting *setting;
    enum FM_SettingInstance instance;
    uint32_t target;    /* Neutral button or bank identity. Zero for live. */
    uint64_t session;   /* Verified edit-session identity for a bank edit. */
};

enum FM_SettingIsoAutoProfile {
    FM_SETTING_ISO_AUTO1 = 1,
    FM_SETTING_ISO_AUTO2,
    FM_SETTING_ISO_AUTO3,
};

enum FM_SettingWhiteBalanceMode {
    FM_SETTING_WB_AUTO = 1, FM_SETTING_WB_DAYLIGHT, FM_SETTING_WB_SHADE,
    FM_SETTING_WB_FLUORESCENT_1, FM_SETTING_WB_FLUORESCENT_2, FM_SETTING_WB_FLUORESCENT_3,
    FM_SETTING_WB_INCANDESCENT, FM_SETTING_WB_UNDERWATER, FM_SETTING_WB_CUSTOM_1,
    FM_SETTING_WB_CUSTOM_2, FM_SETTING_WB_KELVIN,
};

enum FM_SettingBracketBank {
    FM_SETTING_BRACKET_BANK_1,
    FM_SETTING_BRACKET_BANK_2,
};

enum FM_SettingBracketPosition {
    FM_SETTING_BRACKET_FIRST,
    FM_SETTING_BRACKET_SECOND,
    FM_SETTING_BRACKET_THIRD,
};

/* The zero target is reserved for a live reference. */
struct FM_SettingRef FM_StockSettingsIsoAutoRef(const struct FM_StockSetting *, enum FM_SettingIsoAutoProfile);
struct FM_SettingRef FM_StockSettingsRecordModeBankRef(const struct FM_StockSetting *,
    enum FM_SettingRecordModeBank);
struct FM_SettingRef FM_StockSettingsIsoAutoBankRef(const struct FM_StockSetting *, enum FM_SettingIsoAutoProfile,
    enum FM_SettingRecordModeBank);
struct FM_SettingRef FM_StockSettingsWhiteBalanceModeRef(const struct FM_StockSetting *,
    enum FM_SettingWhiteBalanceMode);
struct FM_SettingRef FM_StockSettingsBankEditRef(const struct FM_StockSetting *, uint32_t bank, uint64_t session);
struct FM_SettingRef FM_StockSettingsBracketRef(const struct FM_StockSetting *, enum FM_SettingBracketBank,
    enum FM_SettingBracketPosition);

enum FM_SettingOperation {
    FM_SETTING_READ,
    FM_SETTING_CHOICES,
    FM_SETTING_APPLY,
    FM_SETTING_PREVIEW,
    FM_SETTING_EXTEND,
    FM_SETTING_REPORT_CHANGES,
    FM_SETTING_HOLD,
    FM_SETTING_LIFT,
    FM_SETTING_HIDE_CHOICES,
    FM_SETTING_RELABEL_CHOICES,
    FM_SETTING_RESTORE_PREFERENCE,
    FM_SETTING_OPERATION_COUNT,
};

enum FM_SettingSupport {
    FM_SETTING_UNKNOWN,
    FM_SETTING_ABSENT,
    FM_SETTING_UNSUPPORTED,
    FM_SETTING_SUPPORTED,
};

enum FM_SettingValueForm {
    FM_SETTING_NAME,
    FM_SETTING_STEP_TENTHS, /* Signed tenths of the named adjustment step. */
    FM_SETTING_WB_RED_SHIFT,
    FM_SETTING_WB_BLUE_SHIFT,
    FM_SETTING_EV_THIRDS,
    FM_SETTING_NOISE_REDUCTION_STEPS,
    FM_SETTING_LCD_LEVEL,
    FM_SETTING_PERCENT,
    FM_SETTING_COUNT,
    FM_SETTING_SECONDS,
    FM_SETTING_KELVIN,
    FM_SETTING_FILM_NAME,
    FM_SETTING_SENSITIVITY,
    FM_SETTING_SHUTTER_SECONDS,
    FM_SETTING_ASPECT_RATIO,
    FM_SETTING_VALUE_FORM_COUNT,
};

#define FM_SETTING_VALUE_FORM(form) (1u << (form))

struct FM_SettingValue {
    enum FM_SettingValueForm form;
    union {
        const char *name;
        int32_t number;
        const char *film;
        struct { uint32_t numerator, denominator; } fraction;
    };
};

enum FM_SettingProvenance {
    FM_SETTING_STOCK_USER = 1u << 0,
    FM_SETTING_MOD_APPLY = 1u << 1,
    FM_SETTING_BANK_RECALL = 1u << 2,
    FM_SETTING_BANK_RESET = 1u << 3,
    FM_SETTING_SHOOTING_RESET = 1u << 4,
    FM_SETTING_BOOT_RESTORE = 1u << 5,
    FM_SETTING_RECONCILIATION = 1u << 6,
    FM_SETTING_RECOVERY = 1u << 7,
};

enum FM_SettingWitness {
    FM_SETTING_WITNESS_STORED = 1u << 0,
    FM_SETTING_WITNESS_SHOOTING = 1u << 1,
    FM_SETTING_WITNESS_DEPENDENTS = 1u << 2,
    FM_SETTING_WITNESS_PROCESSING = 1u << 3,
};

enum FM_SettingReadContext {
    FM_SETTING_UI_READ,
    FM_SETTING_STARTUP_READ,
    FM_SETTING_PUBLISHED_READ,
    /* The selected value only: a caller that never looks at availability
     * (recipe capture) does not make the platform ask stock's row query. */
    FM_SETTING_VALUE_READ,
};

enum FM_SettingStockRule {
    FM_SETTING_STOCK_RULE_NONE,
    FM_SETTING_STOCK_RULE_RAW_COMPATIBILITY,
};

#define FM_SETTING_STOCK_RULE_BIT(rule) (1u << (rule))

struct FM_SettingDescription {
    enum FM_SettingSupport support[FM_SETTING_OPERATION_COUNT];
    unsigned int value_forms; /* Bitset of FM_SETTING_VALUE_FORM values. */
    unsigned int ordered_forms; /* Domains permitting nearest lookup. */
    unsigned int change_coverage;
    unsigned int witness;
    unsigned int lift_rules; /* Qualified FM_SETTING_STOCK_RULE_BIT values. */
    bool selected_read;
    bool effective_read;
    bool startup_read;
    bool published_read;
    bool preview_qualified; /* False means a supported preview is provisional. */
};

struct FM_SettingText {
    uint32_t resource;
    char utf8[48];
};

struct FM_SettingDescriptionText {
    uint32_t resource;
    const char *utf8;
};

struct FM_SettingAvailability {
    bool requested_shown;
    bool shown;
    bool allowed;
    struct FM_SettingText reason;
    uint32_t reason_artwork;
};

struct FM_SettingPresentation {
    struct FM_SettingText caption;
    struct FM_SettingDescriptionText description;
    uint32_t menu_artwork;
    uint32_t q_badge;
    uint32_t q_value_artwork;
};

enum FM_SettingExtensionLive {
    FM_SETTING_EXTENSION_IN_FIELD,
    FM_SETTING_EXTENSION_BESIDE_FIELD,
};

enum FM_SettingExtensionDurable {
    FM_SETTING_EXTENSION_SAVED_NAME,
    FM_SETTING_EXTENSION_JOURNAL_SUBSTITUTION,
};

struct FM_SettingExtension {
    enum FM_SettingExtensionLive live;
    enum FM_SettingExtensionDurable durable;
    const char *stand_in;
};

struct FM_SettingChoice {
    uint32_t key;
    const char *saved_name;
    const char *const *aliases;
    size_t alias_count;
    struct FM_SettingValue value;
    struct FM_SettingAvailability availability;
    struct FM_SettingPresentation presentation;
    bool added;
    struct FM_SettingExtension extension;
};

typedef uint64_t FM_SettingRevision;

struct FM_SettingRead {
    FM_SettingRevision revision;
    size_t choice_count;
    bool has_selected;
    uint32_t selected;
    bool has_effective;
    struct FM_SettingValue effective;
    /* A picker can expose its effective choice key separately from its
     * stored selection. The key belongs to this read's revision. */
    bool has_effective_key;
    uint32_t effective_key;
    struct FM_SettingAvailability availability;
    bool unresolved;
};

enum FM_SettingReadResult {
    FM_SETTING_READ_OK,
    FM_SETTING_READ_INVALID,
    FM_SETTING_READ_DENIED,
    FM_SETTING_READ_STALE,
};

enum FM_SettingLookup {
    FM_SETTING_EXACT,
    FM_SETTING_NEAREST,
};

struct FM_SettingSelection {
    uint32_t key;
    FM_SettingRevision revision;
};

enum FM_SettingAdmission {
    FM_SETTING_REFUSED,
    FM_SETTING_REJECTED,
    FM_SETTING_ACCEPTED,
};

enum FM_SettingReason {
    FM_SETTING_REASON_NONE,
    FM_SETTING_BUSY,
    FM_SETTING_PUBLICATION_BLOCKED,
    FM_SETTING_INVALID_REFERENCE,
    FM_SETTING_STALE_REVISION,
    FM_SETTING_DISALLOWED,
    FM_SETTING_OPERATION_UNSUPPORTED,
    FM_SETTING_GROUP_UNRESOLVED,
    FM_SETTING_INVALID_CHOICE,
};

typedef uint64_t FM_SettingToken;

struct FM_SettingRequest {
    enum FM_SettingAdmission admission;
    enum FM_SettingReason reason;
    FM_SettingToken token; /* Nonzero only when accepted. */
};

enum FM_SettingCompletion {
    FM_SETTING_PENDING,
    FM_SETTING_COMMITTED,
    FM_SETTING_FAILED,
    FM_SETTING_SUPERSEDED,
};

enum FM_SettingFailureState {
    FM_SETTING_UNCHANGED,
    FM_SETTING_RESTORED,
    FM_SETTING_UNRESOLVED,
};

enum FM_SettingSave {
    FM_SETTING_SAVE_NONE,
    FM_SETTING_SAVE_PENDING,
    FM_SETTING_SAVE_COMMITTED,
    FM_SETTING_SAVE_FAILED,
};

struct FM_SettingOutcome {
    enum FM_SettingCompletion completion;
    enum FM_SettingFailureState failure;
    enum FM_SettingSave save;
};

typedef uint64_t FM_SettingPreview;
typedef uintptr_t FM_SettingOwner;

enum FM_SettingRule {
    FM_SETTING_HIDE,
    FM_SETTING_HOLD_DISALLOWED,
    FM_SETTING_LIFT_STOCK_RULE,
};

struct FM_SettingRuleRequest {
    enum FM_SettingRule rule;
    enum FM_SettingStockRule stock_rule; /* Required for a stock-rule lift. */
    FM_SettingOwner owner;
    bool choice_only;
    struct FM_SettingSelection selection;
    bool active;
    struct FM_SettingText reason;
    uint32_t artwork;
};

struct FM_SettingChange {
    struct FM_SettingRef ref;
    struct FM_SettingValue value;
    enum FM_SettingProvenance provenance;
    uint64_t recall_identity; /* Zero except for a verified custom-slots recall. */
};

struct FM_SettingObserver {
    void (*changed)(void *, const struct FM_SettingChange *);
    void (*actions_changed)(void *, struct FM_SettingRef);
    void (*pre_restore)(void *, struct FM_SettingRef);
    void *context;
};

/* A reference remains fixed after acceptance. A choice may be dispatched only
 * against the revision that supplied it. Choice strings remain valid through
 * that snapshot. Bank edit references also require the same open session. */
struct FM_SettingDescription FM_StockSettingsDescribe(const struct FM_StockSettings *, const struct FM_StockSetting *);
struct FM_SettingDescription FM_StockSettingsDescribeRef(const struct FM_StockSettings *, struct FM_SettingRef);
bool FM_StockSettingsAvailable(const struct FM_StockSettings *, struct FM_SettingRef);
/* Stock's own status for `key` of the native setting `setting`, for a caller
 * that already holds the stock row: 0 or 1 when the choice may be taken, 2 or
 * 3 when stock holds or hides it, and -1 when the service is not ready or does
 * not carry that setting. */
int FM_StockSettingsNativeAvailability(const struct FM_StockSettings *, unsigned int setting, uint32_t key);
enum FM_SettingReadResult FM_StockSettingsRead(const struct FM_StockSettings *, struct FM_SettingRef,
    enum FM_SettingReadContext, struct FM_SettingRead *);
enum FM_SettingReadResult FM_StockSettingsChoice(const struct FM_StockSettings *, struct FM_SettingRef,
    FM_SettingRevision, size_t index, struct FM_SettingChoice *);
enum FM_SettingReadResult FM_StockSettingsChoiceValue(const struct FM_StockSettings *, struct FM_SettingRef,
    FM_SettingRevision, size_t index, struct FM_SettingChoice *);
bool FM_StockSettingsFindValue(const struct FM_StockSettings *, struct FM_SettingRef,
    FM_SettingRevision, struct FM_SettingValue, enum FM_SettingLookup, struct FM_SettingSelection *);
bool FM_StockSettingsFindName(const struct FM_StockSettings *, struct FM_SettingRef,
    FM_SettingRevision, const char *, struct FM_SettingSelection *);

/* A token becomes terminal only after all stock work it owns drains. A commit
 * follows the setting's witness. Persistence sees the committed logical value. */
struct FM_SettingRequest FM_StockSettingsApply(struct FM_StockSettings *, struct FM_SettingRef,
    struct FM_SettingSelection);
/* Restore a saved preference without applying its effective value in a mode
 * where the setting is unavailable. The provider still validates identity. */
struct FM_SettingRequest FM_StockSettingsRestorePreference(struct FM_StockSettings *, struct FM_SettingRef,
    struct FM_SettingSelection);
bool FM_StockSettingsOutcome(const struct FM_StockSettings *, FM_SettingToken, struct FM_SettingOutcome *);

/* The fixed stock framing guides. Read on the UI task without querying
 * availability. A synchronous commit succeeds only after stock reads back
 * the requested guide. Both operations fail if the body lacks the setting. */
enum FM_FramingGuide {
    FM_GUIDE_GRID_9,
    FM_GUIDE_HD_FRAMING,
    FM_GUIDE_GRID_24,
};
bool FM_StockSettingsReadGuide(const struct FM_StockSettings *, enum FM_FramingGuide *);
bool FM_StockSettingsCommitGuide(struct FM_StockSettings *, enum FM_FramingGuide);

/* A synchronous live choice succeeds only after stock confirms the write. */
enum FM_SettingSyncResult {
    FM_SETTING_SYNC_FAILED,
    FM_SETTING_SYNC_COMMITTED,
    FM_SETTING_SYNC_BUSY,
};
enum FM_SettingSyncResult FM_StockSettingsCommitName(struct FM_StockSettings *, const struct FM_StockSetting *,
    const char *name);

/* Rebuild live processing from the current inputs on the UI task.
 * Does not apply a new selection or write the saved profile. */
void FM_StockSettingsRefreshProcessing(void);

/* Restore just the profile on the UI task, even during startup. The step is
 * 0 for 28mm, 1 for 35mm or 2 for 50mm. No live reads or application. */
enum FM_SettingSyncResult FM_StockSettingsRestoreFocalLength(unsigned int step);

struct FM_SettingRequest FM_StockSettingsBeginPreview(struct FM_StockSettings *, struct FM_SettingRef,
    FM_SettingPreview *);
struct FM_SettingRequest FM_StockSettingsPreview(struct FM_StockSettings *, FM_SettingPreview,
    struct FM_SettingSelection);
struct FM_SettingRequest FM_StockSettingsCommitPreview(struct FM_StockSettings *, FM_SettingPreview,
    struct FM_SettingSelection);
struct FM_SettingRequest FM_StockSettingsCancelPreview(struct FM_StockSettings *, FM_SettingPreview);
enum FM_SettingReason FM_StockSettingsRule(struct FM_StockSettings *, struct FM_SettingRef,
    const struct FM_SettingRuleRequest *);
enum FM_SettingReason FM_StockSettingsRelabel(struct FM_StockSettings *, struct FM_SettingRef,
    struct FM_SettingSelection, const struct FM_SettingPresentation *);
enum FM_SettingReason FM_StockSettingsEnroll(struct FM_StockSettings *, struct FM_SettingRef,
    FM_SettingOwner, const struct FM_SettingChoice *);
bool FM_StockSettingsObserve(struct FM_StockSettings *, const struct FM_SettingObserver *);
/* A menu that hosts a stock picker reports the choice it shows and when its
 * list opens or closes; Resumed is true once stock owns the row again. */
void FM_StockSettingsPresenterShows(struct FM_StockSettings *, struct FM_SettingRef, uint32_t key);
void FM_StockSettingsPresenterList(struct FM_StockSettings *, struct FM_SettingRef, bool open);
bool FM_StockSettingsPresenterResumed(const struct FM_StockSettings *, struct FM_SettingRef);

/* The body's stock settings, from the platform part its wiring selects. */
struct FM_StockSettings *FM_StockSettingsBody(void);

#endif
