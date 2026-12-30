/* COLOR CHROME EFFECT and COLOR CHROME FX BLUE, each OFF, WEAK or STRONG:
 * saturated colors darken on a still's developed picture (lib/color-chrome),
 * before grain and before HALATION, as on the X100VI. OFF / OFF never reads
 * the picture, except on REALA ACE, whose correction is part of the film. How
 * the picture is traversed is lib/still-passes' (fm_still_color.h). Limits and
 * evidence: README.md. */
#include "fm_still_color.h"

#if FM_STILL_HAS_COLOR
#include "fm_action_declare.h"
#include "fm_custom_setting.h"
#include "fm_features.h"
#include "fm_look_order.h"
#include "fm_menu_declare.h"
#include "fm_menu_shooting.h"
#include "fm_still_effect_availability.h"
#include "look.h"
#include "settings.h"
#include "x70_menu.h"
#if FM_STILL_COLOR_LIVE_VIEW
#include "fm_live_view_looks.h"
#endif

#define COLOR_CHROME_OWNER 386u

/* ---- The shot. ---- */

/* The film of the last picture, which the next one probably takes too: the
 * tables are prepared for it. */
static FM_StillFilm film = {.film = FM_STILL_NO_FILM};

static void chrome_chosen(void)
{
    if (FM_STILL_COLOR_FILM_LOOKS)
        film = FM_StillFilmOf(NULL);
    if (!chrome_levels_valid(color_chrome_effect, color_chrome_blue))
        return;
    const FM_StillColorLook look = chrome_look(&film, color_chrome_effect, color_chrome_blue);
    FM_StillColorChosen(&look);
#if FM_STILL_COLOR_LIVE_VIEW
    FM_LiveViewLookChanged_emit();
#endif
}

/* film-sims, on a camera whose film decides the levels: the film changed. */
void ColorChrome_filmChanged(void)
{
    chrome_chosen();
}

static const void *latch(const FM_StillShot *shot)
{
    static FM_StillColorLook look;
    int effect = color_chrome_effect, blue = color_chrome_blue;
    if (!FM_StillInTime(shot))
        return NULL;
    film = FM_StillFilmOf(shot);
#if FM_STILL_COLOR_CONVERTS
    (void)FM_StillColorRecorded(shot, &effect, &blue);
#endif
    if (!chrome_levels_valid(effect, blue))
        return NULL;
    look = chrome_look(&film, effect, blue);
    /* Every bank, level and family leaves a gray pair alone (tests/test_gray.py). */
    if (film.gray || !x70_chrome_applies(look.bank, look.effect, look.blue) || !FM_StillColorTakes(shot))
        return NULL;
    return &look;
}

static int wanted(void)
{
    return color_chrome_effect || color_chrome_blue;
}

FM_STILL_COLOR(color_chrome, COLOR_CHROME_OWNER, latch, wanted);

#if FM_STILL_COLOR_LIVE_VIEW
static void look_asked(const struct FM_LiveViewLookAsked *asked)
{
    const FM_StillFilm next = FM_StillFilmOf(NULL);
    const FM_StillColorLook look = chrome_look(&next, color_chrome_effect, color_chrome_blue);
    *asked->has_chrome = x70_chrome_applies(look.bank, look.effect, look.blue) &&
                         x70_chrome_setting(look.bank, 0, (unsigned int)look.effect, (unsigned int)look.blue,
                                            asked->chrome) == 1;
    *asked->chrome_key = *asked->has_chrome ? look.bank | (unsigned int)look.effect << 4 |
                                              (unsigned int)look.blue << 8 | 1u << 16 : 0;
}
FM_ON(FM_LiveViewLookAsked, look_asked);
#endif

/* ---- Menu. ---- */

#define CHROME_OFF_MODES (FM_StillEffectMode_RAW_ONLY | FM_StillEffectMode_HEIF)
FM_STILL_EFFECT_ACTION_ENABLED(ColorChrome_stillEffectEnabled, CHROME_OFF_MODES)

extern const struct x70_menu_item color_chrome_effect_item, color_chrome_blue_item;

static const char *const level_words[X70_CHROME_LEVELS] = {"OFF", "WEAK", "STRONG"};

#if FM_STILL_COLOR_FILM_LOOKS
/* While the film is the look, both rows show its levels and take no choice;
 * the user's own stay underneath. */
static bool film_chooses(void)
{
    const FM_StillFilm next = FM_StillFilmOf(NULL);
    return chrome_film_has_levels(&next);
}
static int chrome_enabled(uint32_t item)
{
    return !film_chooses() && ColorChrome_stillEffectEnabled(item);
}
static int read_level(int level) { return film_chooses() ? X70_CHROME_STRONG : level; }
static int read_effect(uint32_t item) { (void)item; return read_level(color_chrome_effect); }
static int read_blue(uint32_t item) { (void)item; return read_level(color_chrome_blue); }
static enum FM_Result choose_level(volatile int *level, int value, const struct x70_menu_item *row)
{
    if (value < 0 || value >= X70_CHROME_LEVELS || film_chooses())
        return FM_Result_REJECTED;
    *level = value;
    (void)x70_menu_redraw_after_choice_close(row);
    chrome_chosen();
    return FM_Result_DONE;
}
static enum FM_Result write_effect(uint32_t item, int value)
{
    (void)item;
    return choose_level(&color_chrome_effect, value, &color_chrome_effect_item);
}
static enum FM_Result write_blue(uint32_t item, int value)
{
    (void)item;
    return choose_level(&color_chrome_blue, value, &color_chrome_blue_item);
}
static int count_levels(uint32_t item) { (void)item; return X70_CHROME_LEVELS; }
static void level_option(uint32_t item, int index, struct FM_ActionOption *out)
{
    const char *word = film_chooses() && index == X70_CHROME_STRONG ? "STRONG (SIM)" : level_words[index];
    unsigned int at = 0;
    (void)item;
    out->key = index;
    out->allowed = 1;
    for (; word[at]; ++at)
        out->caption.utf8[at] = word[at];
    out->caption.utf8[at] = 0;
}
#define EFFECT_CHOICES .read = read_effect, .write = write_effect, .count = count_levels, .option = level_option, \
                       .option_limit = X70_CHROME_LEVELS, .enabled = chrome_enabled
#define BLUE_CHOICES .read = read_blue, .write = write_blue, .count = count_levels, .option = level_option, \
                     .option_limit = X70_CHROME_LEVELS, .enabled = chrome_enabled
#else
static const struct FM_ActionChoiceDeclaration level_choices[] = {
    {"OFF", X70_CHROME_OFF}, {"WEAK", X70_CHROME_WEAK}, {"STRONG", X70_CHROME_STRONG},
};
#if !FM_STILL_COLOR_STOCK_EFFECT
static void changed_effect(uint32_t item, int value)
{
    (void)item;
    (void)value;
    (void)x70_menu_redraw_after_choice_close(&color_chrome_effect_item);
    chrome_chosen();
}
#endif
static void changed_blue(uint32_t item, int value)
{
    (void)item;
    (void)value;
    (void)x70_menu_redraw_after_choice_close(&color_chrome_blue_item);
    chrome_chosen();
}
#define EFFECT_CHOICES .value = &color_chrome_effect, FM_CHOICES(level_choices), .changed = changed_effect, \
                       .enabled = ColorChrome_stillEffectEnabled
#define BLUE_CHOICES .value = &color_chrome_blue, FM_CHOICES(level_choices), .changed = changed_blue, \
                     .enabled = ColorChrome_stillEffectEnabled
#endif

#if defined(A7_CARD_TARGET) && !defined(FM_XT20_STOCK_MENU) && !FM_STILL_COLOR_STOCK_EFFECT
/* These lists show 15 characters of a label. */
#define EFFECT_WORD "COLOR CHROME"
#define BLUE_WORD "CHROME FX BLUE"
#else
#define EFFECT_WORD "COLOR CHROME EFFECT"
#define BLUE_WORD "COLOR CHROME FX BLUE"
#endif

#if !FM_STILL_COLOR_STOCK_EFFECT
FM_ACTION(color_chrome_effect, .label = EFFECT_WORD, EFFECT_CHOICES, .settings = &color_chrome_settings);
FM_MENU(color_chrome_effect, VALUE(color_chrome_effect));
#endif
FM_ACTION(color_chrome_blue, .label = BLUE_WORD, BLUE_CHOICES, .settings = &color_chrome_settings);
FM_MENU(color_chrome_blue, VALUE(color_chrome_blue));

#if FM_STILL_COLOR_STOCK_EFFECT
FM_MENU_ATTACH(color_chrome_blue, OPTIONAL(AFTER(shooting.shadow_tone)), ORDER(11));
#elif defined(A7_CARD_TARGET)
/* Two rows after GRAIN EFFECT; where menu-order is built, its layout puts
 * them on pages. */
FM_MENU_ATTACH(color_chrome_effect, AFTER(shooting.grain_effect), ORDER(10));
FM_MENU_ATTACH(color_chrome_blue, AFTER(shooting.grain_effect), ORDER(11));
#elif FM_COLOR_CHROME_ROWS
/* As on the X100VI, on a body whose shooting menu has room for both. */
FM_MENU_ATTACH(color_chrome_effect, AFTER(shooting.shadow_tone), ORDER(10));
FM_MENU_ATTACH(color_chrome_blue, AFTER(shooting.shadow_tone), ORDER(11));
#else
/* One SHOOTING MENU row opening both settings: the stock menu's five camera
 * tabs hold 35 rows, and two top-level rows made it 36 (a sixth tab stock
 * does not draw correctly). */
FM_STILL_EFFECT_MENU_STATUS(ColorChrome_stillEffectStatus, CHROME_OFF_MODES)
void ColorChrome_pageText(struct FM_Text *out)
{
    const char *text = color_chrome_effect > 0 || color_chrome_blue > 0 ? "ON" : "OFF";
    unsigned int index = 0;
    while (text[index] && index + 1 < sizeof out->utf8) {
        out->utf8[index] = text[index];
        ++index;
    }
    out->utf8[index] = 0;
    out->resource = 0;
}
FM_MENU(color_chrome, PAGE("COLOR CHROME", TEXT(ColorChrome_pageText), STATUS(ColorChrome_stillEffectStatus)));
FM_MENU_ATTACH(color_chrome, AFTER(shooting.shadow_tone));
FM_MENU_ATTACH(color_chrome_effect, IN(color_chrome), ORDER(10));
FM_MENU_ATTACH(color_chrome_blue, IN(color_chrome), ORDER(11));
#endif

#if FM_STILL_COLOR_CONVERTS
/* RAW CONVERSION starts from the levels the picture was shot with. */
static int raw_level(int blue)
{
    int levels[2];
    FM_StillColorConversion(&levels[0], &levels[1]);
    return levels[blue];
}
static enum FM_Result set_raw_level(int blue, int value)
{
    int levels[2];
    if (value < 0 || value >= X70_CHROME_LEVELS)
        return FM_Result_REJECTED;
    FM_StillColorConversion(&levels[0], &levels[1]);
    levels[blue] = value;
    FM_StillColorSetConversion(levels[0], levels[1]);
    return FM_Result_DONE;
}
static int read_raw_effect(uint32_t item) { (void)item; return raw_level(0); }
static int read_raw_blue(uint32_t item) { (void)item; return raw_level(1); }
static enum FM_Result write_raw_effect(uint32_t item, int value) { (void)item; return set_raw_level(0, value); }
static enum FM_Result write_raw_blue(uint32_t item, int value) { (void)item; return set_raw_level(1, value); }
FM_ACTION(color_chrome_raw_effect, .label = "COLOR CHROME EFFECT", .read = read_raw_effect,
          .write = write_raw_effect, FM_CHOICES(level_choices));
FM_MENU(color_chrome_raw_effect, VALUE(color_chrome_raw_effect));
FM_MENU_ATTACH(color_chrome_raw_effect, AFTER(raw_conversion.film_simulation), ORDER(10));
FM_ACTION(color_chrome_raw_blue, .label = "COLOR CHROME FX BLUE", .read = read_raw_blue,
          .write = write_raw_blue, FM_CHOICES(level_choices));
FM_MENU(color_chrome_raw_blue, VALUE(color_chrome_raw_blue));
FM_MENU_ATTACH(color_chrome_raw_blue, AFTER(raw_conversion.film_simulation), ORDER(11));
#endif

/* ---- Custom settings carry both levels. ---- */

static int custom_current(int *values)
{
    int effect = color_chrome_effect, blue = color_chrome_blue;
    if (!chrome_levels_valid(effect, blue))
        return 0;
    values[0] = effect;
    values[1] = blue;
    return 1;
}

static void custom_apply(const int *values, int persist)
{
#if !FM_STILL_COLOR_STOCK_EFFECT
    color_chrome_effect = values[0];
#endif
    color_chrome_blue = values[1];
    if (persist)
        FM_NativeSettingsRequestSave(&color_chrome_settings, 0);
    if (persist || FM_STILL_COLOR_PREVIEWS)
        chrome_chosen();
    if (!persist)
        FM_NativeSettingsPublish(&color_chrome_settings);
}

/* recipes on X-Processor 4, which owns no custom setting: FX BLUE alone. */
void ColorChrome_recipeApplyBlue(int blue, int persist)
{
    const int values[] = {color_chrome_effect, blue};
    if (blue != color_chrome_blue && chrome_levels_valid(values[0], blue))
        custom_apply(values, persist);
}

static const struct FM_CustomValue custom_values[] = {
#if FM_STILL_COLOR_STOCK_EFFECT
    {"COLOR CHROME EFFECT", "COLOR CHROME", level_words, 0, 0},
#else
    {"COLOR CHROME EFFECT", "COLOR CHROME", level_words, &color_chrome_effect_item, "color_chrome_effect"},
#endif
    {"COLOR CHROME FX BLUE", "FX BLUE", level_words, &color_chrome_blue_item, "color_chrome_blue"},
};
FM_CUSTOM_SETTING(color_chrome) = {.values = custom_values, .current = custom_current, .apply = custom_apply};
#endif
