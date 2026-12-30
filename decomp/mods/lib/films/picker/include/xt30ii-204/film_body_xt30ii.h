/* The X-T30 II 2.04 binding of lib/films/picker's shared stock-choice code (xpp/choice.c): the FILM SIMULATION
 * property, its first extra key, its added films and the recipe type. */
#ifndef FILM_BODY_H
#define FILM_BODY_H
/* Stock films by stable id, in picker order. */
#define FILM_BODY_STOCK_IDS 0,3,1,13,12,11,15,14,16,20,21,22,23,7,9,8,10,5
/* MONOCHROME, its filters and SEPIA are hidden until the user chooses, as on the X70. */
#define FILM_BODY_STARTS_HIDDEN(id) ((id) - 7u < 4u || (id) == 5)
#include "film_xt30ii.h"
#include "fm_film_xp4.h"

#define FILM_BODY_PROPERTY 0x409u
#define FILM_BODY_FIRST 0x20u
#define FILM_BODY_COUNT XT30II_FILM_COUNT
#define FILM_BODY_CARDS XT30II_FILM_CARDS
#define FILM_BODY_RECIPES xt30ii_film_recipes
/* Classic Neg., ETERNA and Bleach Bypass are already native choices. */
#define FILM_BODY_BUILTINS(X) \
    X(0, 17, "nostalgic_neg") \
    X(1, 18, "reala_ace") \
    X(2, 19, "neutral")
#define FILM_BODY_NAME(index, id, name) name,
#define FILM_BODY_NAMES "nostalgic_neg", "reala_ace", "neutral"
/* Stock sees no change when the added film changes under PROVIA: the body asks it to rebuild. */
#define FILM_BODY_REFRESH FM_FilmXp4_rebuildLive

typedef struct xe4_film_recipe film_body_recipe;
#endif
