/* The X-T20 2.11 binding of lib/films' shared stock-choice code (xpp/choice.c, xpp/cards.c):
 * the body's FILM SIMULATION property, its first extra key, its added films and recipe type. */
#ifndef FILM_BODY_H
#define FILM_BODY_H
#include "film_xt20.h"

/* This body's added films (lib/films/xt20/films.generated.c). */
extern const struct xt20_film_recipe xt20_film_recipes[XT20_FILM_COUNT];

/* UI_SETP_FILM_SIM; an X-Processor Pro target header overrides the X-T20's 0x1d4. */
#ifdef XPP_SETP_FILM_SIM
#define FILM_BODY_PROPERTY ((unsigned int)XPP_SETP_FILM_SIM)
#else
#define FILM_BODY_PROPERTY 0x1d4u
#endif
#define FILM_BODY_FIRST 0x20u       /* above the stock keys (to 0x13) and the 0x16/0x17 sentinels */
#ifdef XPP_FILM_SIMS_CLASSIC_NEG_ONLY
#define FILM_BODY_COUNT 1
#define FILM_BODY_CARDS 0
#define FILM_BODY_RECIPES (xt20_film_recipes + 1)
#define FILM_BODY_BUILTINS(X) X(0, 15, "classic_neg")
#else
#define FILM_BODY_COUNT XT20_FILM_COUNT
enum { FM_XPP_STOCK_FILMS = 9, FM_XPP_FILM_ROWS = FM_XPP_STOCK_FILMS + FILM_BODY_COUNT };
#define FILM_BODY_CARDS XT20_FILM_CARDS
#define FILM_BODY_RECIPES xt20_film_recipes
/* Recipe index, stable visibility ID, settings name. IDs 20..23 belong to
 * stock ACROS variants; LEICA X follows them. Keep existing film IDs stable. */
#define FILM_BODY_BUILTINS(X) \
    X(0, 14, "eterna") \
    X(1, 15, "classic_neg") \
    X(2, 16, "bleach_bypass") \
    X(3, 17, "nostalgic_neg") \
    X(4, 18, "reala_ace") \
    X(5, 19, "neutral") \
    X(6, 24, "leica_x")
#endif
#define FILM_BODY_NAME(index, id, name) name,

/* Stock films by stable id, in picker order. */
#define FILM_BODY_STOCK_IDS 0,3,1,13,12,11,20,21,22,23,7,9,8,10,5
/* A movie's film replaces the stored value, which is not the stable id for stock's ACROS films. */
#define FILM_BODY_STILLS_ONLY(id) ((id) - 20u < 4u)

/* On the X-T20 the native live service detects choice changes in refresh.c. */
#define FILM_BODY_REFRESH 0

typedef struct xt20_film_recipe film_body_recipe;
struct film_recipe;
struct film_user;
void FM_FilmCard_convert(const struct film_recipe *in, film_body_recipe *out);
/* A loaded film with everything the film stage takes from it. */
void FM_FilmCard_convertFilm(const struct film_user *film, film_body_recipe *out);

#endif
