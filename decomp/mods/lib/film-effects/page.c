/* FILM EFFECTS: one SHOOTING MENU row after SHADOW TONE, opening a page of
 * the photo effects that act on a still JPEG after the film look (GRAIN
 * EFFECT, COLOR CHROME and CLARITY stay SHOOTING MENU rows, as on the
 * X100VI). In the order the still passes run, HALATION first, the most used:
 *
 *   HALATION     (halation: STRENGTH, COLOR)          ORDER 10
 *   LIGHT LEAKS  (light-leaks: LEAKS, COLOR, EXPIRED) ORDER 11
 *   FILM BORDERS (film-borders: BORDERS, STYLE)       ORDER 12
 *   NEGATIVE     (film-borders: OFF / ON)             ORDER 13
 *   DATE STAMP   (date-stamp: STAMP, STYLE, FORMAT, CORNER) ORDER 14
 *
 * Each effect keeps its own declaration, settings section and behavior; only
 * its parent row is this page (HALATION's may stand elsewhere: FM_FILM_EFFECTS_HALATION_PLACE).
 * film_effects.h says which bodies list it. The row icons are icons.py's, HALATION's is its own (halation/icon.py). */
#include "film_effects.h"
#include "fm_menu_declare.h"

/* A row's short text, copied into the menu's buffer. */
void FilmEffects_text(struct FM_Text *out, const char *text)
{
    unsigned int index = 0;
    while (text[index] && index + 1 < sizeof out->utf8) {
        out->utf8[index] = text[index];
        ++index;
    }
    out->utf8[index] = 0;
    out->resource = 0;
}

#if FM_FILM_EFFECTS_LISTED
#include "fm_still_effect_availability.h"

/* The effects' own state, each optional (a mod not built leaves it null). */
extern volatile int halation_strength __attribute__((weak));
extern volatile int light_leaks_level __attribute__((weak));
extern volatile int light_leaks_expired __attribute__((weak));
extern volatile int borders_enabled __attribute__((weak));
extern volatile int negative_enabled __attribute__((weak));
extern volatile int date_stamp_on __attribute__((weak));

static int on(volatile int *value)
{
    return value && *value > 0;
}

/* ON while any effect would change the next JPEG. */
void FilmEffects_pageText(struct FM_Text *out)
{
    FilmEffects_text(out, (!FM_FILM_EFFECTS_HALATION_APART && on(&halation_strength)) || on(&light_leaks_level) ||
                              on(&light_leaks_expired) ||
                              on(&borders_enabled) || on(&negative_enabled) || on(&date_stamp_on) ? "ON" : "OFF");
}

/* Every effect on the page is off in the same modes (RAW only, HEIF), so
 * the page row is too: a page whose rows are all disabled does not open on
 * a stock-owned menu (X100T 1.11, where HALATION is the page's only effect). */
FM_STILL_EFFECT_MENU_STATUS(FilmEffects_pageStatus,
                            FM_StillEffectMode_RAW_ONLY | FM_StillEffectMode_HEIF)

FM_MENU(film_effects, PAGE("FILM EFFECTS", TEXT(FilmEffects_pageText), STATUS(FilmEffects_pageStatus)));
FM_MENU_ATTACH(film_effects, AFTER(shooting.shadow_tone));
#endif
