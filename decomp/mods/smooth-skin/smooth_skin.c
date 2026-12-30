/* SMOOTH SKIN EFFECT: OFF / WEAK / STRONG, a SHOOTING MENU row right after
 * the COLOR CHROME settings, and a RAW CONVERSION row after GRAIN EFFECT, as
 * the X100VI orders them.
 *
 * The pass (lib/smooth-skin) applies the law fitted to the X100VI's WEAK and
 * STRONG conversions (edge-preserving: faint texture damped, edges kept) to the
 * developed luma of a still's primary JPEG encode, once per capture, as
 * lib/still-passes' smoothing pass before grain. The X100VI applies both
 * in the same image-processor module. The pass smooths the window the
 * encoder keeps; on EXR II, core 1 and CPU0 each smooth about half of its
 * rows (lib/still-passes' split sequential stage). */
#include "fm_event.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "fm_features.h"
#include "x70_menu.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "fm_still_feature.h"
#include "fm_look_order.h"
#include "x70_smooth_skin.h"
#include "still_pass.h"
#include "fm_custom_setting.h"
#include "x70_makernote.h"
/* The SD card bodies: X-Processor Pro (XPP_TARGET) and X-Processor 4 (XP4_TARGET). */
#if defined(XPP_TARGET) || defined(XP4_TARGET)
#define SMOOTH_SKIN_CARD 1
#endif
#ifdef SMOOTH_SKIN_CARD
#ifndef XPP_SMOOTH_SKIN_AFTER_KEY
#include "fm_a7_menu_projection.h"
#endif
#include "xpp_still.h"
#ifdef XPP_STILL_RAW_CONVERSION
#include "xpp_still_conversion.h"
#endif
#include "xpp_still_binding.h"
#else
#include "fm_still_exr2.h"
#include "x70_still_passes.h"
#include "x70mod.h"
#include "api.h"
#include "media/metadata.h"
#include "native_state_target.h"
#include "fm_raw_conversion.h"

#define PLANE_PITCH 9888u
#define SHOOTING_MODE 3
#endif

/* OFF / WEAK / STRONG (X70_SMOOTH_SKIN_*). */
X70_SHARED volatile int smooth_skin_level;
/* RAW CONVERSION's level: set from the converted RAF when it opens; outside
 * shooting only RAW conversions develop, with this. */
#ifndef SMOOTH_SKIN_CARD
X70_SHARED volatile int smooth_skin_raw;
#endif


static int effective(void)
{
#ifdef SMOOTH_SKIN_CARD
    int level = smooth_skin_level;
#else
    int level = FUJIMOD_NATIVE_MODE() != SHOOTING_MODE ? smooth_skin_raw : smooth_skin_level;
#endif
    if (FM_FEATURE_HIDDEN())
        return X70_SMOOTH_SKIN_OFF;
    return level > X70_SMOOTH_SKIN_OFF && level < X70_SMOOTH_SKIN_LEVELS ? level : X70_SMOOTH_SKIN_OFF;
}

/* ---- Settings: {"level": "weak" | "strong"}; OFF omitted. ---- */

static const char *const stored_levels[X70_SMOOTH_SKIN_LEVELS] = {"off", "weak", "strong"};
static char settings_buffer[24];

static int smooth_skin_decode(const char *text, int length)
{
    jsmntok_t tokens[3];
    struct x70_json json;
    int level = X70_SMOOTH_SKIN_OFF, keys;
    if (x70_json_parse(&json, text, length, tokens, 3) || tokens[0].type != JSMN_OBJECT)
        return -22;
    keys = x70_json_enum(&json, "level", stored_levels, X70_SMOOTH_SKIN_LEVELS, &level);
    if (keys < 0 || keys != tokens[0].size)
        return -22;
    smooth_skin_level = level;
    return 1;
}

static int smooth_skin_encode(struct x70_json_writer *w)
{
    int level = smooth_skin_level;
    if (level < 0 || level >= X70_SMOOTH_SKIN_LEVELS)
        return -1;
    x70_json_text(w, "{");
    if (level) {
        x70_json_text(w, "\"level\":\"");
        x70_json_text(w, stored_levels[level]);
        x70_json_text(w, "\"");
    }
    x70_json_text(w, "}");
    return w->error ? -28 : 0;
}
FM_NATIVE_SETTINGS_SECTION(smooth_skin_settings, WHEN_READY, "smooth-skin",
                           smooth_skin_decode, smooth_skin_encode,
                           settings_buffer, sizeof settings_buffer, 0);

/* ---- Menu. ---- */

static const char *const level_labels[] = {"OFF", "WEAK", "STRONG"};
static const struct FM_ActionChoiceDeclaration level_choices[] = {
    {"OFF", X70_SMOOTH_SKIN_OFF}, {"WEAK", X70_SMOOTH_SKIN_WEAK}, {"STRONG", X70_SMOOTH_SKIN_STRONG}
};
#ifdef SMOOTH_SKIN_CARD
static int settings_ready(uint32_t item)
{
    (void)item;
    return x70_settings_loaded(&smooth_skin_settings);
}
FM_ACTION(smooth_skin, .label = "SMOOTH SKIN EFFECT", .value = &smooth_skin_level,
          FM_CHOICES(level_choices), .enabled = settings_ready, .settings = &smooth_skin_settings);
FM_MENU(smooth_skin, VALUE(smooth_skin));
FM_MENU_ATTACH(smooth_skin, AFTER(shooting.noise_reduction), ORDER(12), RECORD(smooth_skin_item));

static const struct x70_setting_choice native_choices[] = {
    {"OFF", X70_SMOOTH_SKIN_OFF}, {"WEAK", X70_SMOOTH_SKIN_WEAK},
    {"STRONG", X70_SMOOTH_SKIN_STRONG}, {0},
};

extern struct xpp_menu_list ui_shooting_menu_node;
X70_MENU_ITEM(smooth_skin_item, VALUE) = {
#ifdef XPP_SMOOTH_SKIN_AFTER_KEY
    /* A body without the menu projection: the stock I.Q. row the X100VI order puts it after. */
    .parent = &ui_shooting_menu_node, .setup_after_key = XPP_MENU_SETUP_AFTER_KEY(XPP_SMOOTH_SKIN_AFTER_KEY),
#else
    FM_A7_ITEM_OCCURRENCE(smooth_skin_item),
#endif
    .key = FM_FEATURE_KEY, .label = "SMOOTH SKIN EFFECT",
    .file = &smooth_skin_settings, .value = &smooth_skin_level,
    .choices = native_choices, .choice_labels = level_labels,
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,
};
#else
extern const struct x70_menu_item smooth_skin_item, smooth_skin_raw_item;
static void changed(uint32_t item, int value)
{
    (void)item;
    (void)value;
    (void)x70_menu_redraw_after_choice_close(&smooth_skin_item);
}
FM_ACTION(smooth_skin, .label = "SMOOTH SKIN EFFECT", .value = &smooth_skin_level,
          FM_CHOICES(level_choices), .changed = changed, .settings = &smooth_skin_settings);
FM_MENU(smooth_skin, VALUE(smooth_skin));
/* After COLOR CHROME's rows (ORDER 10 and 11) or its page (ORDER 0), both after SHADOW TONE. */
FM_MENU_ATTACH(smooth_skin, AFTER(shadow_tone), ORDER(12));
#endif

/* SMOOTH SKIN EFFECT as a custom setting (lib/custom-settings). */
int smooth_skin_custom_current(int *values)
{
    values[0] = effective();
    return 1;
}
void smooth_skin_custom_apply(const int *values, int persist)
{
    smooth_skin_level = values[0];
    if (persist)
        FM_NativeSettingsRequestSave(&smooth_skin_settings, 0);
    else FM_NativeSettingsPublish(&smooth_skin_settings);
}
#if !defined(SMOOTH_SKIN_CARD) || defined(XPP_RECIPES_FILES)
static const struct FM_CustomValue custom_values[] = {{
    .label = "SMOOTH SKIN EFFECT", .short_label = "SMOOTH SKIN", .texts = level_labels,
#ifdef SMOOTH_SKIN_CARD
    .action = "smooth_skin",
#else
    .row = &smooth_skin_item,
#endif
}};
FM_CUSTOM_SETTING(smooth_skin) = {
    .values = custom_values, .current = smooth_skin_custom_current, .apply = smooth_skin_custom_apply,
};
#endif

/* ---- RAW CONVERSION. ---- */

/* MakerNote: the level the still developed with (0..2), so RAW CONVERSION
 * opens on it. The X100VI's own tag (EXIF writer word +0x64: 0 / 32 / 64)
 * is identified from the reference conversions. */
#if defined(SMOOTH_SKIN_CARD) && defined(XPP_STILL_RAW_CONVERSION)
unsigned int FM_Xt20SmoothSkin_capture(void)
{
    return (unsigned int)effective();
}

static int capture_level(const void *source)
{
    unsigned int values;
    if (!FM_Xt20Raw_captureMaker(source, &values))
        return -1;
    unsigned int level = FM_Xt20Raw_field(values, FM_RAW_SMOOTH_SKIN);
    return level ? (int)(FM_RAW_SMOOTH_SKIN_VERSION | level) : -1;
}

static struct x70_makernote_tag maker_tag = {
    .tag = FM_RAW_SMOOTH_SKIN_TAG, .type = X70_MAKERNOTE_SHORT, .capture_value = capture_level,
};

static void register_makernote(void)
{
    (void)x70_makernote_add_feature(&maker_tag, FM_FEATURE_KEY);
}
FM_ON(FM_BootSettings, register_makernote);

static int raw_read(uint32_t item)
{
    (void)item;
    return (int)FM_Xt20Raw_current(FM_RAW_SMOOTH_SKIN);
}

static enum FM_Result raw_write(uint32_t item, int value)
{
    (void)item;
    if (value < 0 || value >= X70_SMOOTH_SKIN_LEVELS)
        return FM_Result_REJECTED;
    FM_Xt20Raw_apply(FM_RAW_SMOOTH_SKIN, (unsigned int)value);
    return FM_Result_DONE;
}

FM_ACTION(smooth_skin_raw, .label = "SMOOTH SKIN EFFECT", .read = raw_read, .write = raw_write,
          FM_CHOICES(level_choices));
FM_MENU(smooth_skin_raw, VALUE(smooth_skin_raw));
FM_MENU_ATTACH(smooth_skin_raw, AFTER(raw_conversion.sharpness), ORDER(30), RECORD(smooth_skin_raw_entry));

static unsigned int native_raw_get(void)
{
    return (unsigned int)raw_read(0);
}

static void native_raw_set(unsigned int index)
{
    (void)raw_write(0, (int)index);
}

static int native_raw_hidden(void)
{
    return FM_FEATURE_HIDDEN();
}

XPP_MENU_ENTRY(smooth_skin_raw_entry,
    .title = "SMOOTH SKIN EFFECT", .count = X70_SMOOTH_SKIN_LEVELS, .values = level_labels,
    .get = native_raw_get, .set = native_raw_set, .hidden = native_raw_hidden,
    FM_A7_ENTRY_OCCURRENCE(smooth_skin_raw_entry),
    .assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q);

#elif !defined(SMOOTH_SKIN_CARD)
#define MAKER_SMOOTH_SKIN 0x1f05

static unsigned int shot_level(void) { return (unsigned int)effective(); }
X70_SHARED static struct x70_makernote_tag maker_tag = {0, MAKER_SMOOTH_SKIN, X70_MAKERNOTE_SHORT, shot_level};

static int parsed_level = -1;
static void read_level(unsigned char *directory, unsigned char *tiff, struct exif_parser *parser, int result)
{
    (void)tiff;
    (void)parser;
    parsed_level = x70_makernote_short_value(directory, result, MAKER_SMOOTH_SKIN);
}
X70_SHARED static struct x70_makernote_reader maker_reader = {0, read_level};
static void register_makernote(void)
{
    (void)x70_makernote_add(&maker_tag);
    (void)x70_makernote_read(&maker_reader);
}
FM_ON(FM_BootSettings, register_makernote);

static void raw_open(const struct FM_RawConversionOpened *event)
{
    (void)event;
    smooth_skin_raw = parsed_level > X70_SMOOTH_SKIN_OFF && parsed_level < X70_SMOOTH_SKIN_LEVELS ? parsed_level
                                                                                                  : X70_SMOOTH_SKIN_OFF;
}
FM_ON(FM_RawConversionOpened, raw_open);

static void changed_raw(uint32_t item, int value)
{
    (void)item;
    (void)value;
    (void)x70_menu_redraw_after_choice_close(&smooth_skin_raw_item);
}
FM_ACTION(smooth_skin_raw, .label = "SMOOTH SKIN EFFECT", .value = &smooth_skin_raw,
          FM_CHOICES(level_choices), .changed = changed_raw);
FM_MENU(smooth_skin_raw, VALUE(smooth_skin_raw));
/* After GRAIN EFFECT's RAW CONVERSION row (ORDER 20). */
FM_MENU_ATTACH(smooth_skin_raw, AFTER(raw_film_simulation), ORDER(30));
#endif

/* ---- The shot. ---- */

#ifdef SMOOTH_SKIN_CARD
static const void *latch(const FM_StillShot *shot)
{
    static int level;
#ifdef XPP_STILL_RAW_CONVERSION
    unsigned int values;
    if (shot->drive != FM_STILL_SINGLE)
        return NULL;
    if (shot->origin == FM_STILL_RAW_CONVERSION)
        level = (int)FM_XppStill_conversionValue(FM_RAW_SMOOTH_SKIN);
    else if (FM_Xt20Raw_captureRequest(FM_XppStill_recRequest(), &values))
        level = (int)FM_Xt20Raw_field(values, FM_RAW_SMOOTH_SKIN);
    else
        level = effective();
#else
    /* No RAW CONVERSION adapter: every developed still is a capture at the current level. */
    (void)shot;
    level = effective();
#endif
    return level > 0 && level < X70_SMOOTH_SKIN_LEVELS ? &level : NULL;
}
#define SMOOTH_STORAGE XPP_STILL_ARENA
#else
static const void *latch(const FM_StillShot *shot)
{
    static int level;
    const struct x70_still_plane *plane = FM_StillExr2Plane(shot);
    level = effective();
    if (!level || (plane->address & 3u) || (plane->pitch & 3u) ||
        (plane->width & 1u) || plane->pitch > PLANE_PITCH)
        return NULL;
    if (shot->encoded_again) {
        smooth_skin_last_status = 6;
        return NULL;
    }
    return &level;
}
#define SMOOTH_STORAGE 0u

/* Rows core 1 smoothed in the last applied shot (0: CPU0 alone). */
X70_SHARED unsigned int smooth_skin_last_core1_rows;

static void run_finished(const struct FM_StillRunFinished *run)
{
    struct x70_still_fused by;
    (void)run;
    if (FM_StillExr2Traversal(FM_LOOK_SMOOTH, &by))
        smooth_skin_last_core1_rows = by.core1_rows;
}
FM_ON(FM_StillRunFinished, run_finished);
#endif

FM_STILL_PASS(smooth_skin, FM_FEATURE_KEY, FM_LOOK_SMOOTH, .pass = &FM_SmoothSkinStillPass,
              .latch = latch, .storage = SMOOTH_STORAGE);
FM_FEATURE("SMOOTH SKIN EFFECT");
