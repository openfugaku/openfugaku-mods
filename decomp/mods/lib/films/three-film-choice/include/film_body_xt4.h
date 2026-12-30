/* The X-T4 2.12 binding of lib/films' shared stock-choice code (xpp/choice.c), which the X-S10
 * 3.11 and the X-E4 2.01 share: the body's FILM SIMULATION property, its first extra key, its added films and
 * recipe type. Classic Neg., ETERNA and ETERNA BLEACH BYPASS are stock films on this body, so
 * they are not among the four added films. */
#ifndef FILM_BODY_H
#define FILM_BODY_H
/* Stock films by stable id, in picker order. */
#define FILM_BODY_STOCK_IDS 0,3,1,13,12,11,15,14,16,20,21,22,23,7,9,8,10,5
/* MONOCHROME, its filters and SEPIA are hidden until the user chooses, as on the X70. */
#define FILM_BODY_STARTS_HIDDEN(id) ((id) - 7u < 4u || (id) == 5)
#include "film_xt4.h"
#include "fm_film_xp4.h"
/* FILM_BODY_PROPERTY: the body's own, from include/<target>/ (lib.json xp4_targets "include"). */
#include <film_body_property.h>

/* Above the stock keys (0..0x16 in the FSIM rows and the property's setting-code table, 0..0x17 on
 * the X-S10) and the keys just past them, where the X-T3 and X-T20 keep their film enum's count and invalid
 * sentinels; the X-T4's own sentinel check is not traced. */
#define FILM_BODY_FIRST 0x20u
#define FILM_BODY_COUNT XT4_FILM_COUNT
#define FILM_BODY_CARDS XT4_FILM_CARDS
#define FILM_BODY_RECIPES xt4_film_recipes
/* Recipe index, stable visibility ID, SETTINGS.JSN name: the X-T3's IDs and names for the same films.
 * xpp/choice.c maps keys and IDs through it (FM_filmIdForKey, FM_filmKeyForId, FM_filmCaptureId). */
#define FILM_BODY_BUILTINS(X) \
    X(0, 17, "nostalgic_neg") \
    X(1, 18, "reala_ace") \
    X(2, 19, "neutral") \
    X(3, 225, "positive_film")
#define FILM_BODY_NAME(index, id, name) name,
#define FILM_BODY_NAMES "nostalgic_neg", "reala_ace", "neutral", "positive_film"

/* Stock sees no change when the added film changes under PROVIA: the body asks it to rebuild. */
#define FILM_BODY_REFRESH FM_FilmXp4_rebuildLive

typedef struct xt4_film_recipe film_body_recipe;

#endif
