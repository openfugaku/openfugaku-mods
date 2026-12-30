/* FUJIMOD/SETTINGS.JSN section "custom_settings_bkt":
 * {"slot2":0..N, "slot3":0..N, ...[, "grouped_filenames":false]}.
 * 0 in a slot is empty (---); 1..N name the body's stock C1..CN records.
 * `grouped_filenames` defaults to false (OFF) on bodies that support it, and so does `on` on
 * bodies where the mod has its own OFF/ON row (XPP_BKT_CHOICE_ROW).
 * A bad section leaves the previous values. */
#include "x70mod.h"
#include "x70_json.h"
#include "x70_settings.h"
#include "xpp_settings.h"
#ifdef XPP_BKT_WB_RED_FIRST
#include "xpp_menu_stock.h"
#endif
#include "fm_development_bracket.h"
#include "fm_event.h"
#include "fm_setting_bracket.h"
#ifdef XPP_BKT_HAS_GROUPED_NAMES
#include "fm_picture_naming.h"
#endif
#include "custom_settings_bkt.h"

X70_SHARED struct FM_CustomSettingsBkt FM_customSettingsBkt;

static char settings_buffer[320];
static jsmntok_t tokens[48];
/* Read by the frame that develops while the UI task stores it: one word. */
union SavedShift {
    struct FM_BracketShift shift;
    unsigned int word;
};
static union SavedShift saved_shifts[FM_BKT_SAVED_SLOTS];

static void store_shift(unsigned int slot, struct FM_BracketShift shift)
{
    __atomic_store_n(&saved_shifts[slot].word, (union SavedShift){.shift = shift}.word, __ATOMIC_RELEASE);
}

static const char *const slot_keys[5] = { "slot2", "slot3", "slot4", "slot5", "slot6" };

struct FM_BracketShift FM_customSettingsBkt_savedShift(unsigned int context)
{
    union SavedShift saved = {0};
    if (context < FM_BKT_SAVED_SLOTS)
        saved.word = __atomic_load_n(&saved_shifts[context].word, __ATOMIC_ACQUIRE);
    return saved.shift;
}

static int read_shifts(const struct x70_json *json, struct FM_BracketShift *shifts)
{
    int array = x70_json_find(json, 0, "wb_shifts");
    if (array < 0) return 1;
    if (json->tokens[array].type != JSMN_ARRAY ||
        json->tokens[array].size != FM_BKT_SAVED_SLOTS) return 0;

    int token = array + 1;
    for (unsigned int slot = 0; slot < FM_BKT_SAVED_SLOTS; ++slot) {
        const jsmntok_t *item = &json->tokens[token];
        if (item->type == JSMN_PRIMITIVE &&
            FM_JsonIsLiteral(json->text + item->start, item->end - item->start, "null")) {
            ++token;
            continue;
        }
        int mode, red, blue;
        if (item->type != JSMN_ARRAY || item->size != 3 ||
            x70_json_integer(json, token + 1, &mode) || mode < 0 || mode > 11 ||
            x70_json_integer(json, token + 2, &red) || red < -9 || red > 9 ||
            x70_json_integer(json, token + 3, &blue) || blue < -9 || blue > 9)
            return 0;
        shifts[slot] = (struct FM_BracketShift){mode + 1, red, blue};
        token = x70_json_next(json, token);
    }
    return 1;
}

static int read_int(const struct x70_json *json, const char *key, int low, int high, int *out)
{
    int token = x70_json_find(json, 0, key), value;
    if (token < 0) return 0;
    if (x70_json_integer(json, token, &value) < 0 || value < low || value > high) return -22;
    *out = value;
    return 1;
}

#if defined(XPP_BKT_HAS_GROUPED_NAMES) || defined(XPP_BKT_CHOICE_ROW)
static int read_bool(const struct x70_json *json, const char *key, int *out)
{
    int token = x70_json_find(json, 0, key);
    if (token < 0) return 0;
    const jsmntok_t *item = &json->tokens[token];
    if (item->type != JSMN_PRIMITIVE) return -22;
    const char *text = json->text + item->start;
    int length = item->end - item->start;
    if (FM_JsonIsLiteral(text, length, "true")) {
        *out = 1;
        return 1;
    }
    if (FM_JsonIsLiteral(text, length, "false")) {
        *out = 0;
        return 1;
    }
    return -22;
}
#endif

static int decode(const char *text, int length)
{
    struct x70_json json;
    struct FM_CustomSettingsBkt fresh = {0};
    struct FM_BracketShift shifts[FM_BKT_SAVED_SLOTS] = {{0}};
    if (x70_json_parse(&json, text, length, tokens, sizeof tokens / sizeof tokens[0]) ||
        tokens[0].type != JSMN_OBJECT)
        return -22;
    for (unsigned int i = 0; i < FM_BKT_LATER_SLOTS; ++i) {
        int val = 0;
        if (read_int(&json, slot_keys[i], 0, (int)FM_BKT_SAVED_SLOTS, &val) < 0)
            return -22;
        fresh.slots[i] = (unsigned char)val;
    }
#ifdef XPP_BKT_HAS_GROUPED_NAMES
    int grouped = 0;
    if (read_bool(&json, "grouped_filenames", &grouped) < 0)
        return -22;
    fresh.grouped_filenames = (unsigned char)(grouped != 0);
#endif
#ifdef XPP_BKT_CHOICE_ROW
    int on = 0;
    if (read_bool(&json, "on", &on) < 0)
        return -22;
    fresh.on = (unsigned char)on;
#endif
    if (!read_shifts(&json, shifts))
        return -22;
    FM_customSettingsBkt = fresh;
    FM_customSettingsBkt_changed();
    for (unsigned int slot = 0; slot < FM_BKT_SAVED_SLOTS; ++slot)
        store_shift(slot, shifts[slot]);
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    x70_json_text(writer, "{");
    for (unsigned int i = 0; i < FM_BKT_LATER_SLOTS; ++i) {
        if (i) x70_json_text(writer, ",");
        x70_json_text(writer, "\"");
        x70_json_text(writer, slot_keys[i]);
        x70_json_text(writer, "\":");
        x70_json_int(writer, FM_customSettingsBkt.slots[i]);
    }
#ifdef XPP_BKT_HAS_GROUPED_NAMES
    x70_json_text(writer, ",\"grouped_filenames\":");
    x70_json_text(writer, FM_customSettingsBkt.grouped_filenames ? "true" : "false");
#endif
#ifdef XPP_BKT_CHOICE_ROW
    x70_json_text(writer, ",\"on\":");
    x70_json_text(writer, FM_customSettingsBkt.on ? "true" : "false");
#endif
    x70_json_text(writer, ",\"wb_shifts\":[");
    for (unsigned int slot = 0; slot < FM_BKT_SAVED_SLOTS; ++slot) {
        if (slot) x70_json_text(writer, ",");
        struct FM_BracketShift shift = FM_customSettingsBkt_savedShift(slot);
        if (!shift.mode_plus_one) {
            x70_json_text(writer, "null");
            continue;
        }
        x70_json_text(writer, "[");
        x70_json_int(writer, shift.mode_plus_one - 1);
        x70_json_text(writer, ",");
        x70_json_int(writer, shift.red);
        x70_json_text(writer, ",");
        x70_json_int(writer, shift.blue);
        x70_json_text(writer, "]");
    }
    x70_json_text(writer, "]}");
    return writer->error ? -22 : 0;
}

X70_SHARED struct x70_settings_file FM_customSettingsBkt_settings =
    X70_SETTINGS_SECTION("custom_settings_bkt", decode, encode, settings_buffer,
                         sizeof settings_buffer, 0);
XPP_SETTINGS_FILE(FM_customSettingsBkt_settings);

#ifdef XPP_BKT_WB_RED_FIRST
/* Stock saves WB mode/Kelvin in C1-C7, but keeps shifts in the live WB-mode
 * banks. Save the selected mode's shift after the native C-slot copy. This
 * also covers a recipe pinned through the same save operation. */
static void observe_profile_save(unsigned int source, unsigned int destination, unsigned int kind)
{
    if (source != 8 || destination >= FM_BKT_SAVED_SLOTS || kind != 0) return;
    struct FM_BracketShift shift = FM_Development_bracketShiftNow(destination);
    struct FM_BracketShift old = FM_customSettingsBkt_savedShift(destination);
    if (old.mode_plus_one == shift.mode_plus_one && old.red == shift.red && old.blue == shift.blue)
        return;
    store_shift(destination, shift);
    FM_NativeSettingsRequestSave(&FM_customSettingsBkt_settings, 0);
}

static void observe_custom_settings(void)
{
    (void)xpp_menu_stock_profile_copy_observe(observe_profile_save);
}
FM_ON(FM_BootScreenOn, observe_custom_settings);
#endif

/* ---- The plan the camera develops (lib/setting-bracket). Frame 1 is the
 * current settings (CUSTOM 1); a slot of --- keeps them. ---- */

static struct FM_BracketSettings plan(void)
{
    return FM_SettingBracket_plan(FM_customSettingsBkt_captureEnabled() != 0, FM_customSettingsBkt.slots,
                                  FM_BKT_LATER_SLOTS, FM_BKT_SAVED_SLOTS);
}

void FM_customSettingsBkt_changed(void)
{
    FM_Development_setBracketSettings(plan());
#ifdef XPP_BKT_HAS_GROUPED_NAMES
    FM_PictureNaming_setBracketGroupedNames(FM_customSettingsBkt.grouped_filenames != 0);
#endif
}

/* The choice belongs to the drive position, BKT1 or BKT2, which moves without
 * a change here. */
static void settings_asked(const struct FM_BracketSettingsAsked *asked) { *asked->settings = plan(); }
FM_ON(FM_BracketSettingsAsked, settings_asked);

static void shift_asked(const struct FM_BracketShiftAsked *asked)
{
    *asked->shift = FM_customSettingsBkt_savedShift(asked->custom);
}
FM_ON(FM_BracketShiftAsked, shift_asked);
