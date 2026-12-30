/* film_gen_xe4.h for the X-Pro3 2.00 and the X-E4 2.01 (../README.md), as lib/films/xt3's: this body selects films through a
 * stock choice over PROVIA (lib/films' xpp/choice.c), so this header declares only what the shared
 * film_sims.h and the shared mods' sources need to compile. Card films are not ported to this body
 * yet: film_user_publish publishes none (../no_cards.c). */
#ifndef FILM_GEN_H
#define FILM_GEN_H
#include "film_xe4.h"

#define FILM_COUNT XE4_FILM_COUNT           /* the added films, recipe order */
#define FILM_BUILTIN_RANGES(X) X(FILM_FIRST, FILM_COUNT)
#define FILM_USER_FIRST 200                 /* card film file numbers, as the X70's */
#define FILM_USER_LAST 215
#define FILM_USER_CAPACITY XE4_FILM_CARDS
#ifdef XP4_FILMS_XPRO3
#define FILM_STOCK_CHOICES 11               /* X-Pro3 2.00: no ETERNA BLEACH BYPASS */
#else
#define FILM_STOCK_CHOICES 12               /* the I.Q. picker rows (filters as groups) */
#endif
#define FILM_STATIC_CHOICES (FILM_STOCK_CHOICES + XE4_FILM_COUNT)
#define FILM_CHOICE_CAPACITY (FILM_STATIC_CHOICES + FILM_USER_CAPACITY)
#define FILM_MENU_COUNT 1
#define FILM_ICON_NAMES (FILM_STOCK_CHOICES + XE4_FILM_COUNT)
#define FILM_SOURCE_COUNT FILM_ICON_NAMES
#define FILM_CUSTOM_ICON_PICKER 0u          /* no card-film artwork on this body */
#define FILM_CUSTOM_ICON_Q 0u
#define FILM_HS_ROWS 0                      /* no X100VI highlight/shadow rows: lib/films' xpp sources develop no stills */
#define FILM_TOE_ROWS 0                     /* no metered calibration */

struct film_icon_name { const char *name; unsigned int picker, q; };
extern const struct film_icon_name film_icon_names[FILM_ICON_NAMES];
extern unsigned int film_children[2 * FILM_CHOICE_CAPACITY];

#endif
