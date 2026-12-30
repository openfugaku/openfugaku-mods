/* CLARITY adjusts local midtone contrast in the developed still after grain. */
#include <string.h>
#include "fm_event.h"
#include "fm_action_declare.h"
#include "fm_look_order.h"
#include "clarity_capture.h"
#include "x70_json.h"
#include "x70_settings.h"

enum { CLARITY_OWNER = 35, CLARITY_LIMIT = 5 };

FM_NATIVE_SETTINGS_SHARED volatile int clarity_value;
#if !defined(FM_XT20_STOCK_MENU) || !defined(XPP_STILL_RAW_CONVERSION) || !defined(XPP_MAKERNOTE_NATIVE_ABI)
FM_NATIVE_SETTINGS_SHARED volatile int clarity_raw;
#endif
FM_NATIVE_SETTINGS_SHARED volatile int clarity_strength = 1;
extern struct x70_settings_file clarity_settings;

static int valid_value(int value)
{
    return value >= -CLARITY_LIMIT && value <= CLARITY_LIMIT;
}

int FM_ClarityValue(void)
{
    int value = clarity_value;
    return valid_value(value) ? value : 0;
}

int FM_ClarityStrength(void)
{
    int strength = clarity_strength;
    return strength && valid_value(strength) ? strength : 1;
}

static void publish(int value, int strength)
{
    if (FM_CLARITY_SPLIT_SETTING)
        clarity_strength = strength;
    clarity_value = value;
    if (FM_CLARITY_SPLIT_SETTING)
        FM_StillClarityChanged();
}

static void save(int persist)
{
    if (persist)
        FM_NativeSettingsRequestSave(&clarity_settings, 0);
    else
        FM_NativeSettingsPublish(&clarity_settings);
}

static int set_value(int value)
{
    if (!valid_value(value) || value == clarity_value)
        return 0;
    publish(value, FM_CLARITY_SPLIT_SETTING && !value ? FM_ClarityStrength() : value);
    return 1;
}

void FM_ClaritySet(int value, int persist)
{
    if (set_value(value))
        save(persist);
}

void FM_ClaritySetStrength(int strength, int persist)
{
    if (!strength || !valid_value(strength) || strength == clarity_strength)
        return;
    publish(clarity_value ? strength : 0, strength);
    save(persist);
}

int clarity_custom_current(int *values)
{
    values[0] = FM_ClarityNativeValue(FM_ClarityValue(), clarity_raw);
    return 1;
}

void clarity_custom_apply(const int *values, int persist)
{
    FM_ClaritySet(values[0], persist);
}

#if defined(FM_XT20_STOCK_MENU) || defined(XPP_CLARITY_AFTER_KEY) || defined(XPP_RECIPES_FILES)
static unsigned int clarity_custom_snapshot(void)
{
    return (unsigned int)(FM_ClarityStrength() + CLARITY_LIMIT) |
           (FM_ClarityValue() != 0 ? 0x100u : 0u);
}

static void clarity_custom_restore(unsigned int saved)
{
    int strength = (int)(saved & 0xffu) - CLARITY_LIMIT;
    publish(saved & 0x100u ? strength : 0, strength);
}
#endif

/* The same codec understands the signed choice and the saved toggle with
 * its remembered strength. The native setting controls which form is saved. */
static int clarity_decode(const char *text, int length)
{
    jsmntok_t tokens[5];
    struct x70_json json;
    int value = 0, strength = 1, enabled = 0, count = 0;
    if (x70_json_parse(&json, text, length, tokens, 5) || tokens[0].type != JSMN_OBJECT)
        return -22;
    int setting = x70_json_find(&json, 0, "value");
    if (!FM_CLARITY_SPLIT_SETTING || setting >= 0) {
        if (setting >= 0) {
            if (x70_json_integer(&json, setting, &value) || !valid_value(value))
                return -22;
            count = 1;
        }
        strength = value ? value : 1;
    } else {
        int state = x70_json_find(&json, 0, "state");
        int saved_strength = x70_json_find(&json, 0, "strength");
        if (state >= 0) {
            char word[4];
            if (x70_json_string(&json, state, word, sizeof word) < 0)
                return -22;
            enabled = !strcmp(word, "on");
            if (!enabled && strcmp(word, "off"))
                return -22;
            ++count;
        }
        if (saved_strength >= 0) {
            if (x70_json_integer(&json, saved_strength, &strength) || !valid_value(strength) || !strength)
                return -22;
            ++count;
        }
        value = enabled ? strength : 0;
    }
    if (count != tokens[0].size)
        return -22;
    publish(value, strength);
    return 1;
}

static int clarity_encode(struct x70_json_writer *writer)
{
    int value = clarity_value;
    if (!valid_value(value))
        return -22;
    x70_json_text(writer, "{");
    if (FM_CLARITY_SPLIT_SETTING) {
        int strength = FM_ClarityStrength();
        if (value)
            x70_json_text(writer, "\"state\":\"on\"");
        if (strength != 1) {
            x70_json_text(writer, value ? ",\"strength\":" : "\"strength\":");
            x70_json_int(writer, strength);
        }
    } else if (value) {
        x70_json_text(writer, "\"value\":");
        x70_json_int(writer, value);
    }
    x70_json_text(writer, "}");
    return writer->error ? -28 : 0;
}

static char settings_buffer[48];
FM_NATIVE_SETTINGS_SECTION(clarity_settings, WHEN_READY, "clarity",
                           clarity_decode, clarity_encode, settings_buffer, sizeof settings_buffer, 0);

static int strength_for_picture(FM_StillOrigin origin)
{
    int value = FM_ClarityCaptureValue(origin, FM_ClarityValue(), clarity_raw);
    return valid_value(value) ? value : 0;
}

static void clarity_start(void)
{
    FM_StillClarityUse(CLARITY_OWNER, strength_for_picture);
}
FM_ON(FM_BootSettings, clarity_start);
FM_STILL_CLARITY(CLARITY_OWNER);

#define CLARITY_CHOICES(X) \
    X("+5", 5) X("+4", 4) X("+3", 3) X("+2", 2) X("+1", 1) X("0", 0) \
    X("-1", -1) X("-2", -2) X("-3", -3) X("-4", -4) X("-5", -5)
#define LABEL(text, value) text,
const char *const clarity_labels[] = { CLARITY_CHOICES(LABEL) };
#undef LABEL
#define CHOICE(text, value) {text, value},
const struct FM_ActionChoiceDeclaration clarity_choices[] = { CLARITY_CHOICES(CHOICE) };
#undef CHOICE

enum { CLARITY_TAG = 0x1f03 };

static inline unsigned int Clarity_encodeLevel(int level)
{
    return (unsigned int)(level + CLARITY_LIMIT);
}

static inline void Clarity_restoreLevel(unsigned int encoded, bool present)
{
    clarity_raw = present && encoded <= 2 * CLARITY_LIMIT ? (int)encoded - CLARITY_LIMIT : 0;
}

#if FM_PICTURE_METADATA_NATIVE
#include "fm_picture_metadata.h"
#include "fm_raw_conversion.h"

static FM_PictureValue Clarity_outputValue(const void *settings)
{
    int value = settings ? *(const int *)settings : 0;
    return (FM_PictureValue){Clarity_encodeLevel(value), valid_value(value)};
}
FM_PICTURE_TAG(clarity, CLARITY_TAG, SHORT, 1, Clarity_outputValue);

static void clarity_conversion_open(const struct FM_RawConversionOpened *event)
{
    FM_PictureValue value = FM_PictureMetadata_sourceValue(event->source, CLARITY_TAG);
    Clarity_restoreLevel(value.value, value.present);
}
FM_ON(FM_RawConversionOpened, clarity_conversion_open);

static void clarity_conversion_invalidated(const struct FM_RawConversionInvalidated *event)
{
    (void)event;
    Clarity_restoreLevel(0, false);
}
FM_ON(FM_RawConversionInvalidated, clarity_conversion_invalidated);
#else
FM_CLARITY_CAPTURE();
#endif

#if defined(XPP_TARGET) || defined(XP4_TARGET)
static inline int FM_ClaritySettingsLoaded(void)
{
    return x70_settings_loaded(&clarity_settings);
}
#endif

#include "clarity_menu.h"

#if defined(XPP_TARGET) || defined(XP4_TARGET)
#if defined(XP4_TARGET)
#include "fm_custom_extra.h"

static int FM_ClarityExtraGet(void)
{
    return FM_ClarityValue();
}

static void FM_ClarityExtraSet(int value)
{
    FM_ClaritySet(value, 1);
}

static const struct FM_CustomExtra clarity_extra = {"clarity", 0, FM_ClarityExtraGet, FM_ClarityExtraSet};
#elif defined(XPP_RECIPES_FILES)
#include "fm_custom_setting.h"

static const struct FM_CustomValue FM_ClarityRecipeValues[] = {{"CLARITY", "CLARITY", 0, 0}};
FM_CUSTOM_SETTING(clarity) = {
    .values = FM_ClarityRecipeValues,
    .current = clarity_custom_current,
    .apply = clarity_custom_apply,
    .snapshot = clarity_custom_snapshot,
    .restore = clarity_custom_restore,
};
#endif

#if defined(FM_XT20_STOCK_MENU) || defined(XP4_TARGET) || defined(XPP_MENU_IQ_PAGES)
#include "fm_menu_declare.h"

static int FM_ClarityActionReady(uint32_t item)
{
    (void)item;
    return FM_ClaritySettingsLoaded();
}
#endif

#if defined(FM_XT20_STOCK_MENU) || defined(XP4_TARGET)
static int FM_ClarityActionRead(uint32_t item)
{
    (void)item;
    return FM_ClarityValue();
}

static enum FM_Result FM_ClarityActionWrite(uint32_t item, int value)
{
    (void)item;
    if (!valid_value(value))
        return FM_Result_REJECTED;
    FM_ClaritySet(value, 1);
    return FM_Result_DONE;
}

FM_ACTION(clarity, .label = "CLARITY", .read = FM_ClarityActionRead,
          .write = FM_ClarityActionWrite, .enabled = FM_ClarityActionReady,
          FM_CHOICES(clarity_choices));
FM_MENU(clarity, VALUE(clarity));
#ifdef FM_XT20_STOCK_MENU
FM_MENU_ATTACH(clarity, AFTER(shooting.noise_reduction), RECORD(clarity_item));

#if defined(XPP_STILL_RAW_CONVERSION) && defined(XPP_MAKERNOTE_NATIVE_ABI)
static int FM_ClarityRawActionRead(uint32_t item)
{
    (void)item;
    return FM_ClarityRawCurrent();
}

static enum FM_Result FM_ClarityRawActionWrite(uint32_t item, int value)
{
    (void)item;
    if (!valid_value(value))
        return FM_Result_REJECTED;
    FM_ClarityRawApply(value, 1);
    return FM_Result_DONE;
}

static const struct FM_ActionChoiceDeclaration clarity_raw_choices[] = {
    {"OFF", 0}, {"-5", -5}, {"-4", -4}, {"-3", -3}, {"-2", -2}, {"-1", -1},
    {"+1", 1}, {"+2", 2}, {"+3", 3}, {"+4", 4}, {"+5", 5},
};
FM_ACTION(clarity_raw, .label = "CLARITY", .read = FM_ClarityRawActionRead,
          .write = FM_ClarityRawActionWrite, FM_CHOICES(clarity_raw_choices));
FM_MENU(clarity_raw, VALUE(clarity_raw));
FM_MENU_ATTACH(clarity_raw, OPTIONAL(AFTER(raw_conversion.sharpness)), RECORD(raw_clarity_entry));
#endif
#else
/* The X-T4 binds no NOISE REDUCTION occurrence: its stock menu has CLARITY. */
FM_MENU_ATTACH(clarity, OPTIONAL(AFTER(shooting.noise_reduction)), RECORD(clarity_entry));
#endif
#elif defined(XPP_MENU_IQ_PAGES)
static int FM_ClarityStateActionRead(uint32_t item)
{
    (void)item;
    return FM_ClarityValue() != 0;
}

static enum FM_Result FM_ClarityStateActionWrite(uint32_t item, int value)
{
    (void)item;
    if (value != 0 && value != 1)
        return FM_Result_REJECTED;
    FM_ClaritySet(value ? FM_ClarityStrength() : 0, 1);
    return FM_Result_DONE;
}

static int FM_ClarityStrengthActionRead(uint32_t item)
{
    (void)item;
    return FM_ClarityStrength();
}

static enum FM_Result FM_ClarityStrengthActionWrite(uint32_t item, int value)
{
    (void)item;
    if (!value || !valid_value(value))
        return FM_Result_REJECTED;
    FM_ClaritySetStrength(value, 1);
    return FM_Result_DONE;
}

static const struct FM_ActionChoiceDeclaration clarity_state_choices[] = {{"OFF", 0}, {"ON", 1}};
static const struct FM_ActionChoiceDeclaration clarity_strength_choices[] = {
    {"-5", -5}, {"-4", -4}, {"-3", -3}, {"-2", -2}, {"-1", -1},
    {"+1", 1}, {"+2", 2}, {"+3", 3}, {"+4", 4}, {"+5", 5},
};
FM_ACTION(clarity_state, .label = "CLARITY", .read = FM_ClarityStateActionRead,
          .write = FM_ClarityStateActionWrite, .enabled = FM_ClarityActionReady,
          FM_CHOICES(clarity_state_choices));
FM_ACTION(clarity_strength, .label = "STRENGTH", .read = FM_ClarityStrengthActionRead,
          .write = FM_ClarityStrengthActionWrite, .enabled = FM_ClarityActionReady,
          FM_CHOICES(clarity_strength_choices));
FM_MENU(clarity_state, VALUE(clarity_state));
FM_MENU(clarity_strength, VALUE(clarity_strength));
FM_MENU_ATTACH(clarity_state, AFTER(shooting.custom_setting), RECORD(clarity_state_item));
FM_MENU_ATTACH(clarity_strength, AFTER(shooting.custom_setting), RECORD(clarity_strength_item));
#endif

FM_CLARITY_NATIVE_MENU();
#if defined(XP4_TARGET)
FM_CUSTOM_EXTRA_ENROLL(clarity_extra);
#endif

#else
#include "fm_custom_setting.h"
#include "fm_features.h"
#include "fm_menu_declare.h"
#include "fm_still_effect_availability.h"

static const struct FM_CustomValue FM_ClarityCustomValues[] = {
    {"CLARITY", "CLARITY", 0, &clarity_item, "clarity"},
};

FM_STILL_EFFECT_ACTION_ENABLED(Clarity_stillEffectEnabled,
    FM_StillEffectMode_RAW_ONLY | FM_StillEffectMode_HEIF);
FM_CUSTOM_SETTING(clarity) = {
    .values = FM_ClarityCustomValues,
    .current = clarity_custom_current,
    .apply = clarity_custom_apply,
};
FM_FEATURE("CLARITY");

static int action_read(uint32_t item)
{
    (void)item;
    return FM_ClarityValue();
}

static enum FM_Result action_write(uint32_t item, int value)
{
    if (!valid_value(value))
        return FM_Result_REJECTED;
    (void)set_value(value);
    FM_ClarityMenuChanged(item, value);
    return FM_Result_DONE;
}

FM_ACTION(clarity, .label = "CLARITY", .read = action_read, .write = action_write,
          .enabled = Clarity_stillEffectEnabled, FM_CHOICES(clarity_choices),
          .settings = &clarity_settings);
FM_MENU(clarity, VALUE(clarity));
FM_MENU_ATTACH(clarity, AFTER(shooting.noise_reduction));

FM_ACTION(clarity_raw, .label = "CLARITY", .value = &clarity_raw,
          FM_CHOICES(clarity_choices), .changed = FM_ClarityRawMenuChanged);
FM_MENU(clarity_raw, VALUE(clarity_raw));
FM_MENU_ATTACH(clarity_raw, OPTIONAL(AFTER(raw_conversion.sharpness)));
#endif
