/* HALATION: a red-orange glow around light sources on a still's developed
 * picture (lib/halation), after Color Chrome and grain and before LIGHT LEAKS
 * and the film borders. STRENGTH, COLOR and SIZE choose it; OFF, the picture
 * is never read, and the RAF is never touched. How the picture is traversed
 * is lib/still-passes' (fm_still_light.h). Limits and evidence: README.md. */
#include "fm_still_light.h"
#include "fm_still_effects.h"
#include "fm_action_declare.h"
#include "fm_custom_setting.h"
#include "fm_features.h"
#include "fm_look_order.h"
#include "fm_menu_declare.h"
#include "fm_still_effect_availability.h"
#include "settings.h"
#include "words.h"

FM_FEATURE("HALATION");

/* What the body's light draws (lib/halation). */
enum {
    COLORS = FM_STILL_LIGHT_GLOW ? X70_HALO_ALL_COLORS : X70_HALO_COLORS,
    SIZES = FM_STILL_LIGHT_GLOW ? X70_HALO_ALL_SIZES : X70_HALO_SIZES,
};

/* ---- The shot. ---- */

static bool speed_fast(void)
{
#if FM_HALATION_HALF
    return halation_speed != HALATION_FULL;
#else
    return false;
#endif
}

static FM_StillLightLook chosen_look(void)
{
    return (FM_StillLightLook){
        .strength = halation_strength, .color = halation_color, .size = halation_size, .fast = speed_fast(),
    };
}

static int look_valid(const FM_StillLightLook *look)
{
    return look->strength >= X70_HALO_OFF && look->strength < HALATION_STRENGTHS && look->color >= 0 &&
           look->color < COLORS && look->size >= 0 && look->size < SIZES;
}

static void halation_chosen(void)
{
    const FM_StillLightLook look = chosen_look();
    FM_StillLightChosen(&look);
}

static FM_StillLightLook shot_look(void)
{
    FM_StillLightLook look = chosen_look();
    const struct FM_StillDrawnLook *drawn = FM_StillDrawn();
    if (drawn) {
        look.strength = drawn->halo;
        look.color = drawn->halo_color;
    }
    return look;
}

static const void *latch(const FM_StillShot *shot)
{
    static FM_StillLightLook look;
    struct FM_StillEffects asked;
    if (!FM_StillInTime(shot))
        return NULL;
    if (FM_StillEffectsOf(shot, &asked))
        look = (FM_StillLightLook){asked.halation, asked.halation_color, asked.halation_size, false};
    else
        look = shot_look();
    return look.strength != X70_HALO_OFF && look_valid(&look) ? &look : NULL;
}

static int wanted(void)
{
    const FM_StillLightLook look = shot_look();
    return look.strength != X70_HALO_OFF && look_valid(&look);
}

FM_STILL_LIGHT(halation, FM_FEATURE_KEY, latch, wanted);

/* ---- Menu. ---- */

#define HALATION_OFF_MODES (FM_StillEffectMode_RAW_ONLY | FM_StillEffectMode_HEIF)
FM_STILL_EFFECT_ACTION_ENABLED(Halation_stillEffectEnabled, HALATION_OFF_MODES)

extern const struct x70_menu_item halation_strength_item, halation_color_item, halation_size_item;

static const char *const strength_words[] = {
    "OFF", "WEAK", "MEDIUM", "STRONG", "ULTRA",
#if FM_STILL_LIGHT_DISCS
    "RED LIGHT", "RED MEDIUM", "RED STRONG",
#endif
};
static const char *const color_words[] = {"WARM", "NEUTRAL", "RED", "SOURCE"};
static const char *const size_words[] = {HALATION_SMALL_WORD, "MEDIUM", "LARGE", "ULTRA"};

static const struct FM_ActionChoiceDeclaration strength_choices[] = {
    {"OFF", X70_HALO_OFF}, {"WEAK", X70_HALO_WEAK},
#if HALATION_OFFERS_ALL
    {"MEDIUM", X70_HALO_MEDIUM},
#endif
    {"STRONG", X70_HALO_STRONG},
#if HALATION_OFFERS_ALL && !FM_STILL_LIGHT_GLOW
    {"ULTRA", X70_HALO_ULTRA},
#endif
#if FM_STILL_LIGHT_DISCS
    {"RED LIGHT", HALATION_RED_LIGHT}, {"RED MEDIUM", HALATION_RED_MEDIUM}, {"RED STRONG", HALATION_RED_STRONG},
#endif
};
static const struct FM_ActionChoiceDeclaration color_choices[] = {
    {"WARM", X70_HALO_WARM},
#if HALATION_OFFERS_ALL
    {"NEUTRAL", X70_HALO_NEUTRAL},
#endif
    {"RED", X70_HALO_RED},
#if FM_STILL_LIGHT_GLOW
    {"SOURCE", X70_HALO_SOURCE},
#endif
};
static const struct FM_ActionChoiceDeclaration size_choices[] = {
    {HALATION_SMALL_WORD, X70_HALO_SIZE_REALISTIC}, {"MEDIUM", X70_HALO_SIZE_MEDIUM}, {"LARGE", X70_HALO_SIZE_LARGE},
#if FM_STILL_LIGHT_GLOW
    {"ULTRA", X70_HALO_SIZE_ULTRA},
#endif
};

static void changed(const void *row)
{
    FilmEffects_changed(row);
    halation_chosen();
}
static void changed_strength(uint32_t item, int value) { (void)item; (void)value; changed(FM_FILM_EFFECTS_RECORD(halation_strength)); }
static void changed_color(uint32_t item, int value) { (void)item; (void)value; changed(FM_FILM_EFFECTS_RECORD(halation_color)); }
static void changed_size(uint32_t item, int value) { (void)item; (void)value; changed(FM_FILM_EFFECTS_RECORD(halation_size)); }

/* The glow has three strengths. A stored ULTRA (an older SD card, a recipe)
 * is kept, and shows and develops as STRONG. */
#if FM_STILL_LIGHT_GLOW || FM_FILM_EFFECTS_PAGES
static int shown_strength(void)
{
    return FM_STILL_LIGHT_GLOW && halation_strength == X70_HALO_ULTRA ? X70_HALO_STRONG : halation_strength;
}
#endif
#if FM_STILL_LIGHT_GLOW
static int read_strength(uint32_t item) { (void)item; return shown_strength(); }
static enum FM_Result write_strength(uint32_t item, int value)
{
    halation_strength = value;
    changed_strength(item, value);
    return FM_Result_DONE;
}
#define STRENGTH_VALUE .read = read_strength, .write = write_strength
#else
#define STRENGTH_VALUE .value = &halation_strength, .changed = changed_strength
#endif
FM_ACTION(halation_strength, .label = HALATION_STRENGTH_WORD, .short_label = "HALATION", STRENGTH_VALUE,
          .enabled = Halation_stillEffectEnabled, .assign = FM_FILM_EFFECTS_ASSIGN | FM_ASSIGN_WORDED,
          FM_CHOICES(strength_choices), .settings = &halation_settings);
FM_ACTION(halation_color, .label = HALATION_COLOR_WORD, .short_label = "HALATION COLOR", .value = &halation_color,
          .enabled = Halation_stillEffectEnabled, .assign = FM_FILM_EFFECTS_ASSIGN | FM_ASSIGN_WORDED,
          FM_CHOICES(color_choices), .changed = changed_color, .settings = &halation_settings);
FM_ACTION(halation_size, .label = HALATION_SIZE_WORD, .short_label = "HALATION SIZE", .value = &halation_size,
          .enabled = Halation_stillEffectEnabled, .assign = FM_FILM_EFFECTS_ASSIGN | FM_ASSIGN_WORDED,
          FM_CHOICES(size_choices), .changed = changed_size, .settings = &halation_settings);

#if FM_FILM_EFFECTS_PAGES
FM_STILL_EFFECT_MENU_STATUS(Halation_stillEffectStatus, HALATION_OFF_MODES)

/* The row shows the strength. */
void Halation_pageText(struct FM_Text *out)
{
    int strength = shown_strength();
    int on = strength > X70_HALO_OFF && strength < HALATION_STRENGTHS;
    FilmEffects_text(out, on && FM_StillLightPaused() ? FM_N("PAUSED") : strength_words[on ? strength : X70_HALO_OFF]);
}

FM_MENU(halation, PAGE("HALATION", TEXT(Halation_pageText), STATUS(Halation_stillEffectStatus)));
FM_MENU_ATTACH(halation, FM_FILM_EFFECTS_HALATION_PLACE);
#endif
FM_MENU(halation_strength, VALUE(halation_strength));
FM_MENU_ATTACH(halation_strength, FM_FILM_EFFECTS_ROW_PLACE(halation, 10, 338));
FM_MENU(halation_color, VALUE(halation_color));
FM_MENU_ATTACH(halation_color, FM_FILM_EFFECTS_ROW_PLACE(halation, 11, 339));
FM_MENU(halation_size, VALUE(halation_size));
FM_MENU_ATTACH(halation_size, FM_FILM_EFFECTS_ROW_PLACE(halation, 12, 340));

#if FM_HALATION_HALF
static const struct FM_ActionChoiceDeclaration speed_choices[] = {{"FAST", HALATION_FAST}, {"BEST", HALATION_FULL}};
extern const struct x70_menu_item halation_speed_item;
static void changed_speed(uint32_t item, int value) { (void)item; (void)value; changed(FM_FILM_EFFECTS_RECORD(halation_speed)); }
FM_ACTION(halation_speed, .label = "SPEED", .value = &halation_speed,
          .enabled = Halation_stillEffectEnabled,
          FM_CHOICES(speed_choices), .changed = changed_speed, .settings = &halation_settings);
FM_MENU(halation_speed, VALUE(halation_speed));
FM_MENU_ATTACH(halation_speed, FM_FILM_EFFECTS_ROW_PLACE(halation, 13, 346));
#endif

/* ---- Custom settings carry the strength, the color and the size. ---- */

static int custom_current(int *values)
{
    const FM_StillLightLook look = chosen_look();
    /* The red discs have no place in a custom setting. */
    if (!look_valid(&look) || look.strength >= X70_HALO_STRENGTHS)
        return 0;
    values[0] = look.strength;
    values[1] = look.color;
    values[2] = look.size;
    return 1;
}

static void choose(int strength, int color, int size, int persist)
{
    halation_strength = strength;
    halation_color = color;
    halation_size = size;
    halation_chosen();
    if (persist)
        FM_NativeSettingsRequestSave(&halation_settings, 0);
    else
        FM_NativeSettingsPublish(&halation_settings);
}

static void custom_apply(const int *values, int persist)
{
    choose(values[0], values[1], values[2], persist);
}

static unsigned int custom_snapshot(void)
{
    return (unsigned int)halation_strength | (unsigned int)halation_color << 8 | (unsigned int)halation_size << 16;
}

static void custom_restore(unsigned int saved)
{
    choose((int)(saved & 255u), (int)(saved >> 8 & 255u), (int)(saved >> 16), 0);
}

static const struct FM_CustomValue custom_values[] = {
    {"HALATION STRENGTH", "HALATION", strength_words, FM_FILM_EFFECTS_RECORD(halation_strength), "halation_strength"},
    {"HALATION COLOR", "HALATION COLOR", color_words, FM_FILM_EFFECTS_RECORD(halation_color), "halation_color"},
    {"HALATION SIZE", "HALATION SIZE", size_words, FM_FILM_EFFECTS_RECORD(halation_size), "halation_size"},
};
FM_CUSTOM_SETTING(halation) = {
    .values = custom_values, .current = custom_current, .apply = custom_apply,
    .snapshot = custom_snapshot, .restore = custom_restore,
};
