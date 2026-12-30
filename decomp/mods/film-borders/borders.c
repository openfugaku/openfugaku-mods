/* FILM BORDERS: a film's frame burned over the edges of a still's developed
 * picture (lib/film-border), once per capture, after Color Chrome, grain,
 * HALATION and the light leaks and before the date stamp. No picture pixel is
 * resampled and only border pixels are written; the RAF is never touched. The
 * edge print names the film and, where recipes says so, the recipe. The pass
 * is pass.c, which inverts the picture first with NEGATIVE on (negative.c).
 * Limits and evidence: README.md. */
#include "pass.h"
#include "fm_action_declare.h"
#include "fm_camera_model.h"
#include "fm_custom_setting.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_look_order.h"
#include "fm_menu_declare.h"
#include "fm_picture_effects.h"
#include <string.h>
#include "fm_recipe_in_use.h"
#include "fm_still_effect_availability.h"
#include "fm_still_film.h"
#include "negative.h"
#include "settings.h"
#include "words.h"

FM_FEATURE("FILM BORDERS");

/* ---- Menu. ---- */

#define BORDERS_OFF_MODES (FM_StillEffectMode_RAW_ONLY | FM_StillEffectMode_HEIF)
FM_STILL_EFFECT_ACTION_ENABLED(Borders_enabled, BORDERS_OFF_MODES)

#if FM_FILM_EFFECTS_ONE_ROW
static int read_one(uint32_t item)
{
    (void)item;
    return one_choice();
}

static enum FM_Result write_one(uint32_t item, int value)
{
    (void)item;
    return choose_one(value) ? FM_Result_DONE : FM_Result_REJECTED;
}

static const struct FM_ActionChoiceDeclaration one_row_choices[] = {
    {"OFF", 0, 0, "off"},
    {"35MM NEGATIVE", 1, 0, "negative"},
    {"35MM SLIDE", 2, 0, "slide"},
    {"INSTANT", 3, 0, "instant"},
    {"THIN BLACK", 4, 0, "thin"},
    {"35-TO-120", 5, 0, "conversion"},
};
FM_ACTION(film_borders, .label = "FILM BORDERS", .read = read_one, .write = write_one,
          .enabled = Borders_enabled, FM_CHOICES(one_row_choices), .settings = &borders_settings);
FM_MENU(film_borders, VALUE(film_borders));
FM_MENU_ATTACH(film_borders, FM_FILM_EFFECTS_PAGE_PLACE(28));
#else
#if FM_FILM_EFFECTS_RECORDS
extern const struct x70_menu_item borders_enabled_item, borders_style_item;
#endif

static const char *const mode_words[] = {"OFF", "ON"};
static const char *const style_words[FM_BORDER_STYLES] = {
    "35MM NEGATIVE", "35MM SLIDE", "INSTANT", "THIN BLACK", "35-TO-120",
};
static const struct FM_ActionChoiceDeclaration mode_choices[] = {{"OFF", 0}, {"ON", 1}};
static const struct FM_ActionChoiceDeclaration style_choices[] = {
    {"35MM NEGATIVE", FM_BORDER_NEGATIVE}, {"35MM SLIDE", FM_BORDER_SLIDE}, {"INSTANT", FM_BORDER_INSTANT},
    {"THIN BLACK", FM_BORDER_THIN}, {"35-TO-120", FM_BORDER_CONVERSION},
};

static void changed(const void *row)
{
    FilmEffects_changed(row);
    borders_chosen();
}
static void changed_enabled(uint32_t item, int value) { (void)item; (void)value; changed(FM_FILM_EFFECTS_RECORD(borders_enabled)); }
static void changed_style(uint32_t item, int value) { (void)item; (void)value; changed(FM_FILM_EFFECTS_RECORD(borders_style)); }

FM_ACTION(borders_enabled, .label = BORDERS_WORD, .short_label = "FILM FRAME", .value = &borders_enabled,
          .enabled = Borders_enabled, .assign = FM_FILM_EFFECTS_ASSIGN,
          FM_CHOICES(mode_choices), .changed = changed_enabled, .settings = &borders_settings);
FM_ACTION(borders_style, .label = STYLE_WORD, .short_label = "FILM FRAME STYLE", .value = &borders_style,
          .enabled = Borders_enabled, .assign = FM_FILM_EFFECTS_ASSIGN,
          FM_CHOICES(style_choices), .changed = changed_style, .settings = &borders_settings);

#if FM_FILM_EFFECTS_PAGES
FM_STILL_EFFECT_MENU_STATUS(Borders_pageStatus, BORDERS_OFF_MODES)

/* The row shows the style. */
void FilmBorders_pageText(struct FM_Text *out)
{
    const int choice = one_choice();
    FilmEffects_text(out, choice ? style_words[choice - 1] : "OFF");
}

FM_MENU(borders, PAGE(BORDERS_PAGE_WORD, TEXT(FilmBorders_pageText), STATUS(Borders_pageStatus)));
FM_MENU_ATTACH(borders, FM_FILM_EFFECTS_PAGE_PLACE(12));
#endif
FM_MENU(borders_enabled, VALUE(borders_enabled));
FM_MENU_ATTACH(borders_enabled, FM_FILM_EFFECTS_ROW_PLACE(borders, 10, 347));
FM_MENU(borders_style, VALUE(borders_style));
FM_MENU_ATTACH(borders_style, FM_FILM_EFFECTS_ROW_PLACE(borders, 11, 348));

/* ---- Custom settings carry BORDERS and STYLE, not the frame counter. ---- */

static int custom_current(int *values)
{
    const int enabled = borders_enabled, style = borders_style;
    if (!borders_valid(enabled, style))
        return 0;
    values[0] = enabled;
    values[1] = style;
    return 1;
}

static void custom_apply(const int *values, int persist)
{
    borders_enabled = values[0];
    borders_style = values[1];
    borders_chosen();
    if (persist)
        FM_NativeSettingsRequestSave(&borders_settings, 0);
    else
        FM_NativeSettingsPublish(&borders_settings);
}

static const struct FM_CustomValue custom_values[] = {
    {"FILM BORDERS", "FILM BORDERS", mode_words, FM_FILM_EFFECTS_RECORD(borders_enabled), "borders_enabled"},
    {"FILM BORDERS STYLE", "BORDER STYLE", style_words, FM_FILM_EFFECTS_RECORD(borders_style), "borders_style"},
};
FM_CUSTOM_SETTING(film_borders) = {.values = custom_values, .current = custom_current, .apply = custom_apply};
#endif

/* ---- The shot. ---- */

static void borders_chosen(void)
{
    FM_StillBorderChosen(one_choice() == FM_BORDER_CONVERSION + 1);
}

/* The film by its simple base name (ACROS, MONOCHROME, not their filters or
 * variants), or the camera when it is not known. */
static const char *film_name(uint32_t film)
{
    static char name[FM_BORDER_LABEL_SIZE];
    const char *known = FM_StillFilmName(film);
    if (known && *known && FM_Border_film_base(known, name, sizeof name))
        return name;
    static const char maker[] = "FUJIFILM ";
    size_t length = strlen(FM_CameraModel_name);
    if (length > sizeof name - sizeof maker)
        length = sizeof name - sizeof maker;
    memcpy(name, maker, sizeof maker - 1);
    memcpy(name + sizeof maker - 1, FM_CameraModel_name, length);
    name[sizeof maker - 1 + length] = 0;
    return name;
}

static const FM_BorderLook *look_of(int choice, bool negative, bool advance, uint32_t film, const char *recipe)
{
    static FM_BorderLook look;
    if (!choice && !negative)
        return NULL;
    look = (FM_BorderLook){
        .style = choice - 1, .frame = (unsigned int)borders_frame, .negative = negative, .advance = advance,
        .film = film_name(film), .recipe = recipe,
    };
    return &look;
}

static const void *latch(const FM_StillShot *shot)
{
    const struct FM_StillDrawnLook *drawn = FM_StillDrawn();
    const int choice = !drawn ? one_choice() : drawn->border > 1 ? drawn->border - 1 : 0;
    const bool negative = Negative_on();
    if (!shot->small)
        FM_BorderStartPicture();
    if (shot->output != FM_STILL_JPEG || !FM_StillInTime(shot))
        return NULL;
    if (shot->encoded_again) {
        if (choice)
            borders_last_status = 6;
        if (negative)
            negative_last_status = 6;
        return NULL;
    }
    const FM_StillFilm film = FM_StillFilmOf(shot);
    return look_of(choice, negative, shot->origin == FM_STILL_CAPTURE && !shot->small,
                   film.recorded ? film.film : FM_STILL_NO_FILM, FM_RecipeInUse_name());
}

/* ---- A photo combined from a series: the look its photos went without. ---- */

/* The field of lib/picture-effects: style + 1, NEGATIVE << 3, and the film. */
static void answer_effects(const struct FM_PictureEffectsAsked *asked)
{
    const unsigned int choice = (unsigned int)one_choice(), negative = Negative_on();
    if (FM_FEATURE_HIDDEN() || !Borders_enabled(0))
        return;
    *asked->settings |= (choice | negative << 3) << FM_PICTURE_EFFECTS_BORDERS;
    if (choice)
        *asked->settings |= (FM_StillFilmOf(NULL).film & 0x1ffu) << FM_PICTURE_EFFECTS_FILM;
}
FM_ON(FM_PictureEffectsAsked, answer_effects);

/* The recipe of the series is not known. */
static const void *combined(const struct FM_PictureEffectsFinish *photo)
{
    const unsigned int value = FM_PictureEffects_field(photo->settings, FM_PICTURE_EFFECTS_BORDERS, 4);
    FM_BorderStartPicture();
    if ((value & 7u) > FM_BORDER_STYLES)
        return NULL;
    return look_of((int)(value & 7u), value >> 3, true,
                   FM_PictureEffects_field(photo->settings, FM_PICTURE_EFFECTS_FILM, 9), NULL);
}

FM_STILL_PASS(borders, FM_FEATURE_KEY, FM_LOOK_BORDER, .pass = &FM_BorderPass, .latch = latch, .combined = combined);
FM_STILL_BORDER_ALSO(borders);
