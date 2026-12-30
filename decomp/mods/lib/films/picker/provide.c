/* The body's stock films, the added films and the SD card's, for lib/films. */
#include "fm_event.h"
#include "x70mod.h"
#include <string.h>
#include "film_sims.h"
#include "fm_films.h"
#include "fm_film_names.h"
#include "target/fm_film_look.h"
#include "x70_walkthrough_native.h"

/* 0 (the X-T1): hiding MONOCHROME takes it off the pickers only, and a stored one develops as stock's. */
#ifndef FILM_HIDDEN_MONOCHROME_AS_ACROS
#define FILM_HIDDEN_MONOCHROME_AS_ACROS 1
#endif

#define BUILTIN_RANGE(first, count) NATIVE_CHOICE_RANGE(builtin_films_##first, film_children, first, first, count);
FILM_BUILTIN_RANGES(BUILTIN_RANGE)

/* MakerNote FilmMode of a still of an added film: values of our own, apart from Fuji's. */
#define MAKER_BUILTIN 0xf100u
#define MAKER_SD_CARD 0xf200u
/* Neutral precedes the ACROS films (generate.py ENUM_ORDER). */
#define NEUTRAL (FILM_ACROS_FIRST - 1)

/* Picker places: SD card films that ask for it go before Neutral and the monochrome films, the others last. */
enum { PLACE_AFTER_COLOR = 100, PLACE_NEUTRAL_ON = 200, PLACE_LAST = 400 };

static int built_in(unsigned int film)
{
    return film >= FILM_FIRST && film < FILM_FIRST + FILM_COUNT;
}

static FM_FilmTone tone_of(unsigned int film)
{
    return film == 5 || film - 7u < 4u || film - FILM_ACROS_FIRST < FILM_ACROS_COUNT ? FM_FILMS_MONOCHROME : FM_FILMS_COLOR;
}

static void copy(char *out, unsigned int size, const char *text)
{
    unsigned int i;
    for (i = 0; text && text[i] && i + 1 < size; ++i) out[i] = text[i];
    out[i] = 0;
}

/* The film_static_order entries of one source, by their place in it. */
static bool describe_static(unsigned int index, FM_Film *film, int added)
{
    unsigned int k;
    for (k = 0; k < FILM_STATIC_CHOICES; ++k) {
        unsigned int id = film_static_order[k];
        if (built_in(id) != added || index--)
            continue;
        memset(film, 0, sizeof *film);
        film->id = id;
        film->source = added ? FM_FILMS_BUILT_IN : FM_FILMS_STOCK;
        film->tone = tone_of(id);
        film->place = k < FILM_AFTER_COLOR ? k : PLACE_NEUTRAL_ON + k;
        film->icon = id;
        film->artwork = film_identity_icon((int)id);
        film->starts_hidden = id == 5 || id - 7u < 4u;  /* SEPIA; MONOCHROME, which ACROS replaces */
        /* A stock film keeps its original shooting-row text; an added one has its picker's. */
        film->caption = added ? film_static_records[FILM_DESCRIPTION_TABLE][k][FILM_NAME_WORD] : film_static_stock_value_resources[k];
        copy(film->identity, sizeof film->identity, FM_FilmNames_name((int)id));
        copy(film->label, sizeof film->label, FM_FilmNames_name((int)id));
        return true;
    }
    return false;
}

static unsigned int stock_count(void) { return FILM_STOCK_CHOICES; }
static bool describe_stock(unsigned int index, FM_Film *film) { return describe_static(index, film, 0); }
static FM_FilmSet stock = {.source = FM_FILMS_STOCK, .count = stock_count, .describe = describe_stock};

static unsigned int built_in_count(void) { return film_builtin_enabled ? FILM_STATIC_CHOICES - FILM_STOCK_CHOICES : 0; }
static bool describe_built_in(unsigned int index, FM_Film *film) { return describe_static(index, film, 1); }
static FM_FilmAnswer built_in_look(FM_FilmId film, const FM_FilmDevelopment *development, FM_FilmLook *look)
{
    unsigned int index = film - FILM_FIRST;
    int still;
    if (!film_builtin_enabled || !built_in(film))
        return FM_FILM_STOCK;
    if (!look)
        return FM_FILM_ADDED;
    still = development->purpose == FM_FILM_STILL &&
            !(film_still_srgb_direct[index] && development->color_space == FM_FILM_SRGB);
    *look = (FM_FilmLook){
        .recipe = (still ? film_still_recipes : film_recipes)[index],
        .maker_code = (unsigned short)(MAKER_BUILTIN + index),
        .ported = film != NEUTRAL,
        .monochrome_detail = film - FILM_ACROS_FIRST < FILM_ACROS_COUNT,
        .working_codes = still && film_still_working[index],
    };
    return FM_FILM_ADDED;
}
static FM_FilmSet built_ins = {.source = FM_FILMS_BUILT_IN, .count = built_in_count, .describe = describe_built_in,
                               .look = built_in_look};

static unsigned int sd_card_count(void) { return film_cards_enabled ? FM_FilmIdentity_loadedCount() : 0; }
static bool describe_sd_card(unsigned int index, FM_Film *film)
{
    const struct film_user *user = &film_users.films[index];
    unsigned int line, i;
    memset(film, 0, sizeof *film);
    film->id = user->id;
    film->source = FM_FILMS_SD_CARD;
    film->place = user->after_color ? PLACE_AFTER_COLOR : PLACE_LAST;
    film->icon = user->id;
    film->artwork = film_identity_icon((int)user->id);
    copy(film->identity, sizeof film->identity, user->file);
    copy(film->label, sizeof film->label, user->name);
    film->line_count = user->line_count < FM_FILMS_LINES ? user->line_count : FM_FILMS_LINES;
    for (line = 0; line < film->line_count; ++line)
        for (i = 0; i < FM_FILMS_LINE; ++i)
            film->lines[line][i] = user->lines[line][i];
    return user->id != 0;
}
static FM_FilmAnswer sd_card_look(FM_FilmId film, const FM_FilmDevelopment *development, FM_FilmLook *look)
{
    const struct film_user *user;
    (void)development;
    if (film < FILM_USER_FIRST || film > FILM_USER_LAST)
        return FM_FILM_STOCK;
    /* A film whose file is not loaded (yet) develops as PROVIA, whether or not SD card films are enrolled. */
    user = film_user_find(film);
    if (look) {
        *look = (FM_FilmLook){.maker_code = (unsigned short)(MAKER_SD_CARD + film - FILM_USER_FIRST)};
        if (user)
            look->recipe = user->recipe;
    }
    return user ? FM_FILM_ADDED : FM_FILM_BUSY;
}
static FM_FilmSet sd_card = {.source = FM_FILMS_SD_CARD, .count = sd_card_count, .describe = describe_sd_card,
                             .look = sd_card_look};

/* The camera's own setting holds the film for stills. */
static bool read_setting(FM_FilmId *film)
{
    *film = *(const volatile unsigned int *)FILM_NATIVE_VALUE_ADDRESS;
    return true;
}
int ui_apply_setting(int setting, int value);
static bool apply_setting(FM_FilmId film)
{
    ui_apply_setting(FILM_NATIVE_SETTING, (int)(film >= FILM_USER_FIRST ? FILM_USER_KEY(film) : film));
    return true;
}
static const FM_FilmSetting setting = {.read = read_setting, .apply = apply_setting};

static void start(void)
{
#if FILM_HIDDEN_MONOCHROME_AS_ACROS
    /* Hidden MONOCHROME films develop as ACROS and its filters: standard, red, yellow, green in ID order. */
    static const unsigned char acros[] = {0, 2, 1, 3};
    unsigned int i;
    for (i = 0; i != 4; ++i)
        (void)FM_Films_substitute(7 + i, FILM_ACROS_FIRST + acros[i]);
#endif
    (void)FM_Films_provide(&stock);
    (void)FM_Films_provide(&built_ins);
    (void)FM_Films_provide(&sd_card);
}
FM_ON(FM_BootSettings, start);

/* Applying a setting is code the camera loads after FM_BootSettings. */
static void own_setting(void) { (void)FM_Films_setSetting(&setting); }
FM_ON(FM_BootScreenOn, own_setting);
