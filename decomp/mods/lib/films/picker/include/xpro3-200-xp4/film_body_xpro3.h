/* The X-Pro3 2.00 binding of lib/films shared stock-choice code (xpp/choice.c): the FILM SIMULATION property 0x3d4,
 * its added films (lib/films/picker/xpro3-200-xp4: NOSTALGIC NEGATIVE, REALA ACE, LEICA X, SUPERIA 400, PORTRA 400,
 * CINESTILL 800T NIGHT, KODAK GOLD 200 and CINESTILL 800T DAY on keys 0x20..0x27, ETERNA BLEACH BYPASS on 0x28, and
 * KO's film sims on 0x29..0x30)
 * and the recipe type. CLASSIC Neg. and ETERNA are stock on this body (native over ported); ETERNA BLEACH BYPASS is
 * not, so it is an added film. No name plate: the X-Pro3 picker draws the name as text. In the X-E4
 * set the CINESTILL 800T pair folds into one row and the added rows follow XE4_FILM_ORDER after ETERNA; main's lib/menu-stock-choices has neither, so each film is its own row, in key order, after SEPIA. */
#ifndef FILM_BODY_H
#define FILM_BODY_H
/* Stock films by stable id, in picker order. */
#define FILM_BODY_STOCK_IDS 0,3,1,13,12,11,15,14,20,21,22,23,7,9,8,10,5
/* MONOCHROME, its filters and SEPIA are hidden until the user chooses, as on the X70. */
#define FILM_BODY_STARTS_HIDDEN(id) ((id) - 7u < 4u || (id) == 5)
#include "film_xe4.h"
#include "fm_film_xp4.h"

#define FILM_BODY_PROPERTY 0x3d4u   /* FILM SIMULATION on X-Pro3 2.00 (tables 0x13cd540 / 0x13a7d40 / 0x13bcee0) */
#define FILM_BODY_FIRST XE4_FILM_FIRST  /* 0x20: above the stock keys (to 0x15) */
#define FILM_BODY_COUNT XE4_FILM_COUNT
#define FILM_BODY_CARDS XE4_FILM_CARDS
#define FILM_BODY_RECIPES xe4_film_recipes
/* Recipe index, stable film id (rows.c of lib/films/picker/xpro3-200-xp4). */
#define FILM_BODY_BUILTINS(X) \
    X(0, 17, 0) X(1, 18, 0) X(2, 213, 0) X(3, 204, 0) X(4, 206, 0) X(5, 214, 0) X(6, 215, 0) X(7, 216, 0) X(8, 16, 0) \
    X(9, 217, 0) X(10, 218, 0) X(11, 219, 0) X(12, 220, 0) X(13, 221, 0) X(14, 222, 0) X(15, 223, 0) X(16, 224, 0)
/* The LUT film rows' ids in lib/films: their SD card numbers, 200 on, are films of the body here. */
#define FILM_BODY_SD_CARD_FILM(id) ((id) + 40u)
/* SETTINGS.JSN names of the added films, recipe order (generate_xe4.py FILMS, --body xpro3-200): the X-E4 names, then
 * KO's film sims' slugs (decomp/mods/ko-film-sims/looks.json). */
#define FILM_BODY_NAMES "nostalgic_neg", "reala_ace", "leica_x", "superia_400", "portra_400", "cinestill_800t", \
    "kodak_gold_200", "cinestill_800t_day", "bleach_bypass", "ko_gold", "ko_ultramax", "ko_e100", "ko_portra", "ko_c200", \
    "ko_pro_400h", "ko_100", "ko_superia_x_tra"
/* One name per added film: a short list leaves null names, and lib/films' choice then fails to enroll (no added film
 * shows anywhere). */
_Static_assert(sizeof((const char *[]){ FILM_BODY_NAMES }) / sizeof(const char *) == XE4_FILM_COUNT,
               "FILM_BODY_NAMES must name every added film");

/* The added films are two sets, each enabled by its own mod (lib/films xpp/choice.c): set 0, the nine above
 * (film-sims, film_register_builtin), and set 1, KO's film sims (decomp/mods/ko-film-sims, film_register_set(1)).
 * A set's rows are shown and its recipes run only while its mod has registered it. */
#define FILM_BODY_SETS 2
#define FILM_BODY_SET_OF(index) ((index) >= XE4_FILM_KO_FIRST ? 1u : 0u)

/* Stock sees no change when the added film changes under PROVIA: the body asks it to rebuild (refresh.c). */
#define FILM_BODY_REFRESH FM_FilmXp4_rebuildLive

typedef struct xe4_film_recipe film_body_recipe;

#endif
