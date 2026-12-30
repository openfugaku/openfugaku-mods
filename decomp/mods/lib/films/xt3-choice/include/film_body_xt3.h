/* The X-T3 5.11 binding of lib/films' shared stock-choice code (xpp/choice.c): the body's
 * FILM SIMULATION property, its first extra key, its added films and recipe type. ETERNA is a
 * stock film on this body, so there are five added films. */
#ifndef FILM_BODY_H
#define FILM_BODY_H
/* Stock films by stable id, in picker order. */
#define FILM_BODY_STOCK_IDS 0,3,1,13,12,11,14,20,21,22,23,7,9,8,10,5
/* MONOCHROME, its filters and SEPIA are hidden until the user chooses, as on the X70. */
#define FILM_BODY_STARTS_HIDDEN(id) ((id) - 7u < 4u || (id) == 5)
#include "film_xt3.h"
#include "fm_film_xp4.h"

#define FILM_BODY_PROPERTY 0x2fcu   /* UI_SETP_FILM_SIM */
#define FILM_BODY_FIRST 0x20u       /* above the stock keys (to 0x13) and the 0x16/0x17 sentinels */
#define FILM_BODY_COUNT XT3_FILM_COUNT
#define FILM_BODY_CARDS XT3_FILM_CARDS
#define FILM_BODY_RECIPES xt3_film_recipes
/* Recipe index, stable film id (../rows.c). */
#define FILM_BODY_BUILTINS(X) \
    X(0, 15, "classic_neg") \
    X(1, 16, "bleach_bypass") \
    X(2, 17, "nostalgic_neg") \
    X(3, 18, "reala_ace") \
    X(4, 19, "neutral")
/* SETTINGS.JSN names of the added films, recipe order. */
#define FILM_BODY_NAMES "classic_neg", "bleach_bypass", "nostalgic_neg", "reala_ace", "neutral"

/* Stock sees no change when the added film changes under PROVIA: the body asks it to rebuild. */
#define FILM_BODY_REFRESH FM_FilmXp4_rebuildLive
#define FILM_BODY_BRACKET_SLOT FM_FilmXt3_bracketSlot

typedef struct xt3_film_recipe film_body_recipe;

#endif
