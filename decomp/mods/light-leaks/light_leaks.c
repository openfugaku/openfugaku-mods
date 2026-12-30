/* LIGHT LEAKS: a soft warm glow entering from an edge or corner, drawn anew
 * for each still (lib/light-leaks), now and then none, and with EXPIRED a
 * slight color cast, faded blacks and flatter contrast. It acts on the
 * developed picture before its JPEG is encoded, after HALATION and before the
 * film borders and the date stamp (pass.c). Off, the picture is never read,
 * and the RAF is never touched. Limits and evidence: README.md. */
#include <string.h>
#include "pass.h"
#include "fm_action_declare.h"
#include "fm_custom_setting.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_look_order.h"
#include "fm_menu_declare.h"
#include "fm_picture_effects.h"
#include "fm_still_effects.h"
#include "fm_still_effect_availability.h"
#include "settings.h"
#include "words.h"
#include "x70_timer_clock.h"

FM_FEATURE("LIGHT LEAKS");

/* ---- Menu. ---- */

#define LEAKS_OFF_MODES (FM_StillEffectMode_RAW_ONLY | FM_StillEffectMode_HEIF)
FM_STILL_EFFECT_ACTION_ENABLED(LightLeaks_stillEffectEnabled, LEAKS_OFF_MODES)

extern const struct x70_menu_item light_leaks_level_item, light_leaks_color_item, light_leaks_expired_item;

#if FM_FILM_EFFECTS_ONE_ROW
static int read_one_row(uint32_t item)
{
    (void)item;
    return one_row_value();
}

static enum FM_Result write_one_row(uint32_t item, int value)
{
    (void)item;
    return choose_one_row(value) ? FM_Result_DONE : FM_Result_REJECTED;
}

static const struct FM_ActionChoiceDeclaration one_row_choices[] = {
    {"OFF", 0, 0, "off"},
    {"SUBTLE WARM", 1, 0, "subtle-warm"},
    {"SUBTLE RED", 2, 0, "subtle-red"},
    {"SUBTLE RAINBOW", 3, 0, "subtle-rainbow"},
    {"STRONG WARM", 4, 0, "strong-warm"},
    {"STRONG RED", 5, 0, "strong-red"},
    {"STRONG RAINBOW", 6, 0, "strong-rainbow"},
};
FM_ACTION(light_leaks, .label = "LIGHT LEAKS", .read = read_one_row, .write = write_one_row,
          .enabled = LightLeaks_stillEffectEnabled, FM_CHOICES(one_row_choices), .settings = &light_leaks_settings);
FM_MENU(light_leaks, VALUE(light_leaks));
FM_MENU_ATTACH(light_leaks, FM_FILM_EFFECTS_PAGE_PLACE(26));
#else
static const char *const level_words[] = {"OFF", SUBTLE_WORD, STRONG_WORD, MID_WORD};
static const struct FM_ActionChoiceDeclaration level_choices[] = {
    {"OFF", X70_LEAK_OFF}, {SUBTLE_WORD, X70_LEAK_SUBTLE},
#if OFFERS_MID
    {MID_WORD, X70_LEAK_MID},
#endif
    {STRONG_WORD, X70_LEAK_STRONG},
};
static const struct FM_ActionChoiceDeclaration color_choices[] = {
    {"WARM", X70_LEAK_WARM}, {"RED", X70_LEAK_RED}, {"RAINBOW", X70_LEAK_RAINBOW},
};
static const struct FM_ActionChoiceDeclaration expired_choices[] = {{"OFF", 0}, {"ON", 1}};

static void changed_level(uint32_t item, int value) { (void)item; (void)value; FilmEffects_changed(FM_FILM_EFFECTS_RECORD(light_leaks_level)); }
static void changed_color(uint32_t item, int value) { (void)item; (void)value; FilmEffects_changed(FM_FILM_EFFECTS_RECORD(light_leaks_color)); }
static void changed_expired(uint32_t item, int value)
{
    (void)item;
    (void)value;
    FilmEffects_changed(FM_FILM_EFFECTS_RECORD(light_leaks_expired));
}

FM_ACTION(light_leaks_level, .label = LEVEL_WORD, .short_label = PAGE_WORD, .value = &light_leaks_level,
          .enabled = LightLeaks_stillEffectEnabled, .assign = FM_FILM_EFFECTS_ASSIGN,
          FM_CHOICES(level_choices), .changed = changed_level, .settings = &light_leaks_settings);
FM_ACTION(light_leaks_color, .label = COLOR_WORD, .short_label = "LIGHT LEAK COLOR", .value = &light_leaks_color,
          .enabled = LightLeaks_stillEffectEnabled, .assign = FM_FILM_EFFECTS_ASSIGN,
          FM_CHOICES(color_choices), .changed = changed_color, .settings = &light_leaks_settings);
FM_ACTION(light_leaks_expired, .label = EXPIRED_WORD, .short_label = "LIGHT LEAK AGING", .value = &light_leaks_expired,
          .enabled = LightLeaks_stillEffectEnabled, .assign = FM_FILM_EFFECTS_ASSIGN,
          FM_CHOICES(expired_choices), .changed = changed_expired, .settings = &light_leaks_settings);

#if FM_FILM_EFFECTS_PAGES
FM_STILL_EFFECT_MENU_STATUS(LightLeaks_stillEffectStatus, LEAKS_OFF_MODES)

/* The row shows the level, or EXPIRED when only that is on. */
void LightLeaks_pageText(struct FM_Text *out)
{
    int level = light_leaks_level;
    int shown = level > 0 && level < X70_LEAK_LEVELS;
    FilmEffects_text(out, !shown && light_leaks_expired ? EXPIRED_WORD : level_words[shown ? level : X70_LEAK_OFF]);
}

FM_MENU(light_leaks, PAGE(PAGE_WORD, TEXT(LightLeaks_pageText), STATUS(LightLeaks_stillEffectStatus)));
FM_MENU_ATTACH(light_leaks, FM_FILM_EFFECTS_PAGE_PLACE(11));
#endif
FM_MENU(light_leaks_level, VALUE(light_leaks_level));
FM_MENU_ATTACH(light_leaks_level, FM_FILM_EFFECTS_ROW_PLACE(light_leaks, 10, 341));
FM_MENU(light_leaks_color, VALUE(light_leaks_color));
FM_MENU_ATTACH(light_leaks_color, FM_FILM_EFFECTS_ROW_PLACE(light_leaks, 11, 342));
FM_MENU(light_leaks_expired, VALUE(light_leaks_expired));
FM_MENU_ATTACH(light_leaks_expired, FM_FILM_EFFECTS_ROW_PLACE(light_leaks, 12, 343));

#if X70_LEAK_RANDOM_MODEL
static const struct FM_ActionChoiceDeclaration random_choices[] = {{DRAWN_WORD, 1}, {PLAIN_WORD, 0}};
FM_ACTION(light_leaks_random, .label = RANDOM_WORD, .short_label = "LIGHT LEAK PLACEMENT",
          .value = &light_leaks_random, .assign = FM_FILM_EFFECTS_ASSIGN,
          FM_CHOICES(random_choices), .settings = &light_leaks_settings);
FM_MENU(light_leaks_random, VALUE(light_leaks_random));
FM_MENU_ATTACH(light_leaks_random, FM_FILM_EFFECTS_ROW_PLACE(light_leaks, 13, 344));
#endif

/* ---- Custom settings carry the level, the color and EXPIRED. ---- */

static int custom_current(int *values)
{
    int level = light_leaks_level, color = light_leaks_color, expired = light_leaks_expired;
    /* A saved MID has no place in a custom setting. */
    if (level < X70_LEAK_OFF || level > X70_LEAK_STRONG || color < 0 || color >= X70_LEAK_COLORS || expired < 0 ||
        expired > 1)
        return 0;
    values[0] = level;
    values[1] = color;
    values[2] = expired;
    return 1;
}

static void choose(int level, int color, int expired, int persist)
{
    light_leaks_level = level;
    light_leaks_color = color;
    light_leaks_expired = expired;
    if (persist)
        FM_NativeSettingsRequestSave(&light_leaks_settings, 0);
    else
        FM_NativeSettingsPublish(&light_leaks_settings);
}

static void custom_apply(const int *values, int persist)
{
    choose(values[0], values[1], values[2], persist);
}

static unsigned int custom_snapshot(void)
{
    return (unsigned int)light_leaks_level | (unsigned int)light_leaks_color << 8 | (unsigned int)light_leaks_expired << 16;
}

static void custom_restore(unsigned int saved)
{
    choose((int)(saved & 255u), (int)(saved >> 8 & 255u), (int)(saved >> 16), 0);
}

static const char *const color_words[] = {"WARM", "RED", "RAINBOW"};
static const char *const switch_words[] = {"OFF", "ON"};
static const struct FM_CustomValue custom_values[] = {
    {"LIGHT LEAKS", "LIGHT LEAKS", level_words, FM_FILM_EFFECTS_RECORD(light_leaks_level), "light_leaks_level"},
    {"LIGHT LEAKS COLOR", "LEAKS COLOR", color_words, FM_FILM_EFFECTS_RECORD(light_leaks_color), "light_leaks_color"},
    {"LIGHT LEAKS EXPIRED", "EXPIRED", switch_words, FM_FILM_EFFECTS_RECORD(light_leaks_expired), "light_leaks_expired"},
};
FM_CUSTOM_SETTING(light_leaks) = {
    .values = custom_values, .current = custom_current, .apply = custom_apply,
    .snapshot = custom_snapshot, .restore = custom_restore,
};
#endif

/* ---- The shot. ---- */

/* Tests: a nonzero word is every shot's seed. */
volatile unsigned int light_leaks_seed_override;

/* A new seed per shot: the clock, a counter, the previous seed and the
 * picture's place in memory, so two shots in one tick or after a power cycle
 * still differ. */
unsigned int FM_LightLeaksSeed(uintptr_t picture)
{
    static unsigned int counter, previous;
    struct timer_clock_sample now;
    unsigned int seed = light_leaks_seed_override;
    if (seed)
        return seed;
    if (x70_timer_clock_read(&now))
        now.timestamp = 0;                  /* the rest still differs */
    seed = now.timestamp * 0x9e3779b1u ^ ++counter * 0x85ebca6bu ^ previous * 0xc2b2ae35u ^
           (unsigned int)picture * 0x27d4eb2fu;
    seed ^= seed >> 15;
    previous = seed;
    return seed;
}

static FM_LeaksLook chosen_look(void)
{
    /* RANDOM EFFECTS always draws with the random model. */
    const struct FM_StillDrawnLook *drawn = FM_StillDrawn();
    if (drawn)
        return (FM_LeaksLook){.level = drawn->leak ? drawn->leak - 1 : X70_LEAK_OFF, .color = drawn->leak_color,
                              .expired = drawn->leak_expired, .random = 1};
    return (FM_LeaksLook){.level = light_leaks_level, .color = light_leaks_color, .expired = light_leaks_expired,
                          .random = light_leaks_random};
}

static const void *latch(const FM_StillShot *shot)
{
    static FM_LeaksLook look;
    static unsigned int shared;     /* the small preview's leak, for its main picture */
    struct FM_StillEffects asked;
    if (shot->output != FM_STILL_JPEG || !FM_StillInTime(shot))
        return NULL;
    look = chosen_look();
    if (FM_StillEffectsOf(shot, &asked))
        look = (FM_LeaksLook){.level = asked.leaks, .color = asked.leaks_color, .expired = asked.leaks_expired,
                              .random = 1, .seed = light_leaks_seed_override ? 0 : asked.leak_seed};
    const bool enabled = FM_LightLeaksEnabled(&look);
    look.small = shot->small;
    if (shot->small && enabled) {
        shared = look.seed = FM_LightLeaksSeed((uintptr_t)shot->source);
    } else if (shot->origin == FM_STILL_CAPTURE) {
        /* Taken whether or not this picture draws it, so that no later one does. */
        if (!look.seed)
            look.seed = shared;
        shared = 0;
    }
    return enabled ? &look : NULL;
}

static int wanted(void)
{
    const FM_LeaksLook look = chosen_look();
    return FM_LightLeaksEnabled(&look);
}

/* ---- A photo combined from a series: the look its photos went without. ---- */

/* The field of lib/picture-effects: level, color << 2, expired << 4. */
static void answer_effects(const struct FM_PictureEffectsAsked *asked)
{
    const FM_LeaksLook look = chosen_look();
    if (!FM_FEATURE_HIDDEN() && FM_LightLeaksEnabled(&look) && look.level >= 0 && look.level < X70_LEAK_LEVELS &&
        LightLeaks_stillEffectEnabled(0))
        *asked->settings |= (unsigned int)(look.level | look.color << 2 | (look.expired != 0) << 4) << FM_PICTURE_EFFECTS_LEAKS;
}
FM_ON(FM_PictureEffectsAsked, answer_effects);

static const void *combined(const struct FM_PictureEffectsFinish *photo)
{
    static FM_LeaksLook look;
    unsigned int value = FM_PictureEffects_field(photo->settings, FM_PICTURE_EFFECTS_LEAKS, 5);
    look = (FM_LeaksLook){.level = (int)(value & 3u), .color = (int)(value >> 2 & 3u), .expired = (int)(value >> 4),
                          .random = light_leaks_random};
    return FM_LightLeaksEnabled(&look) ? &look : NULL;
}

FM_STILL_PASS(leaks, FM_FEATURE_KEY, FM_LOOK_LEAK, .pass = &FM_LightLeaksPass, .latch = latch, .combined = combined,
              .wanted = wanted);
