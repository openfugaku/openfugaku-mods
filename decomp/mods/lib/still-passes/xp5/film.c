#include "dispatch.h"

/* The film number stock keeps with each photo, as lib/films' ids. The menus
 * number films differently (stock-settings' fm_stock_film_names.def). */
static const uint8_t ids[] = {
    [0x00] = 0, [0x01] = 1, [0x02] = UINT8_MAX, [0x03] = 3, [0x04] = UINT8_MAX, [0x05] = 5, [0x06] = UINT8_MAX,
    [0x07] = 7, [0x08] = 8, [0x09] = 9, [0x0a] = 10,       /* MONOCHROME */
    [0x0b] = 11, [0x0c] = 12, [0x0d] = 13,
    [0x0e] = 20, [0x0f] = 20, [0x10] = 20, [0x11] = 20,     /* ACROS and its filters */
    [0x12] = 14, [0x13] = 15, [0x14] = 16, [0x15] = 17, [0x16] = 18,
};

/* As the stock menus spell them, without the filters. */
static const char *const names[] = {
    [0] = "PROVIA", [1] = "ASTIA", [3] = "Velvia", [5] = "SEPIA",
    [7] = "MONOCHROME", [8] = "MONOCHROME", [9] = "MONOCHROME", [10] = "MONOCHROME",
    [11] = "PRO Neg.", [12] = "PRO Neg.", [13] = "CLASSIC CHROME", [14] = "ETERNA",
    [15] = "CLASSIC Neg.", [16] = "ETERNA BLEACH BYPASS", [17] = "NOSTALGIC Neg.",
    [18] = "REALA ACE", [20] = "ACROS",
};

FM_StillFilm FM_StillXP5Film(uint32_t value)
{
    const bool known = value < sizeof ids && ids[value] != UINT8_MAX;
    return (FM_StillFilm){.recorded = known, .film = known ? ids[value] : FM_STILL_NO_FILM};
}

const char *FM_StillXP5FilmName(uint32_t film)
{
    return film < sizeof names / sizeof names[0] ? names[film] : NULL;
}

static void answer_film(const struct FM_StillFilmAsked *asked)
{
    if (asked->shot && asked->shot->film)
        *asked->film = *(const FM_StillFilm *)asked->shot->film;
}
FM_ON(FM_StillFilmAsked, answer_film);

static void answer_name(const struct FM_StillFilmNameAsked *asked)
{
    *asked->name = FM_StillXP5FilmName(asked->film);
}
FM_ON(FM_StillFilmNameAsked, answer_name);
