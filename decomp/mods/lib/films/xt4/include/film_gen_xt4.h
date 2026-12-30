/* film_gen.h for the X-T4 2.12. As on the X-T3 (lib/films/xt3), this body selects films through
 * a stock choice over PROVIA (lib/films' xpp/choice.c), so this header declares only what the
 * shared film_sims.h and the shared mods' sources need to compile.
 *
 * Card films (lib/film-storage's shared loader and parser, lib/films/picker's xpp/cards.c) publish on the X-S10
 * 3.11; the X-T4 publishes none (../../picker/xpp/no_cards.c). The file numbers are the X70's, so a card
 * carries the same files on both. film_icon_names lists every X70 slug the stock films and the added films
 * cover, so the `base`, `icon` and `table` values the X70 accepts are accepted here; the icons have no
 * artwork on this body (0), and film_sources holds what a card film starts from
 * (../../picker/xpp/film_sources_xt4.generated.c). */
#ifndef FILM_GEN_H
#define FILM_GEN_H
#include "film_xt4.h"

#define FILM_COUNT XT4_FILM_COUNT           /* the added films, recipe order */
#define FILM_BUILTIN_RANGES(X) X(FILM_FIRST, FILM_COUNT)
#define FILM_USER_FIRST 200                 /* card film file numbers, as the X70's */
#define FILM_USER_LAST 215
#define FILM_USER_CAPACITY XT4_FILM_CARDS
#define FILM_STATIC_CHOICES (11 + XT4_FILM_COUNT)
#define FILM_STOCK_CHOICES 11
#define FILM_CHOICE_CAPACITY (FILM_STATIC_CHOICES + FILM_USER_CAPACITY)
#define FILM_MENU_COUNT 1
#define FILM_SOURCE_COUNT 18                /* 11 stock slugs, ETERNA, Classic Neg. and Bleach Bypass (stock here), then the
                                             * four added films */
#define FILM_ICON_NAMES (FILM_SOURCE_COUNT + 1)   /* and LEICA X, an icon only (the built-in card film names it) */
#define FILM_CUSTOM_ICON_PICKER 0u          /* no card-film artwork on this body */
#define FILM_CUSTOM_ICON_Q 0u
#define FILM_HS_ROWS 0                      /* no X100VI highlight/shadow rows: lib/films' xpp sources develop no stills */
#define FILM_TOE_ROWS 0                     /* no metered calibration */

struct film_icon_name { const char *name; unsigned int picker, q; };
extern const struct film_icon_name film_icon_names[FILM_ICON_NAMES];
extern const unsigned int film_custom_icons[2];   /* card-film artwork: picker, Q (0 here) */
extern unsigned int film_children[2 * FILM_CHOICE_CAPACITY];

/* What carries a card film to this body, per base (../../picker/xpp/film_sources_xt4.generated.c, film_sources order), as
 * lib/films/xt3's xt3_card_base: a card file's matrix and chroma are the X70's version of the base times a
 * change, and file * factor >> XT4_CARD_BASE_SHIFT is that change on this body's version (factor =
 * inverse(X70 base) * this body's base). chroma is a 2 x 2 in the file's order, CrCr, CrCb, CbCr, CbCb. */
#define XT4_CARD_BASE_SHIFT 14
struct xt4_card_base {
    short matrix[9];
    short chroma[4];
    unsigned char base;             /* the base's stored film value; 0 (PROVIA) for an added film */
    unsigned char slot;             /* the slot stock answers for it */
};
extern const struct xt4_card_base xt4_card_bases[FILM_SOURCE_COUNT];

#endif
