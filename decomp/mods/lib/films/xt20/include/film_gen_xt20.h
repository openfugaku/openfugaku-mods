/* film_gen.h for the X-T20 2.11 (../README.md). On the X70 lib/films' generator writes this
 * header with the native picker layout; this body has none, so it declares only what the
 * shared film_sims.h and the shared mods' sources need to compile: lib/films' X-T20 object
 * (../../xpp) defines film_register_builtin/cards and the enabled flags, and nothing defines the
 * X70 picker arrays. film_children is named only in X70 walkthrough records, which the
 * build drops (decomp/tools/test_mod_xpp.py), so it has no definition here.
 *
 * Card films (films/files and lib/film-storage, lib/films' xpp/cards.c): the file
 * numbers are the X70's, so a card carries the same files on both bodies; this body loads up
 * to XT20_FILM_CARDS of them. film_icon_names lists every X70 slug, so `base`, `icon` and
 * `table` values the X70 accepts are accepted here too; the icons have no artwork on this
 * body (0) and film_sources holds what a card film starts from
 * (../../xpp/film_sources.generated.c, from lib/films/picker/xpp/generate.py). */
#ifndef FILM_GEN_H
#define FILM_GEN_H
#include "film_xt20.h"

#ifdef XPP_FILM_SIMS_CLASSIC_NEG_ONLY
#define FILM_BUILTIN_RANGES(X) X(0x20, 1)
#else
#define FILM_BUILTIN_RANGES(X) X(0x20, XT20_FILM_COUNT)
#endif
#define FILM_COUNT XT20_FILM_COUNT          /* the added films, recipe order */
#define FILM_USER_FIRST 200                 /* card film file numbers, as the X70's */
#define FILM_USER_LAST 215
#define FILM_USER_CAPACITY XT20_FILM_CARDS
#define FILM_STATIC_CHOICES (11 + XT20_FILM_COUNT)
#define FILM_STOCK_CHOICES 11
#define FILM_CHOICE_CAPACITY (FILM_STATIC_CHOICES + FILM_USER_CAPACITY)
#define FILM_MENU_COUNT 1
#define FILM_ICON_NAMES 22                  /* 11 stock slugs, the seven added films, then ACROS and its filters */
#define FILM_SOURCE_COUNT FILM_ICON_NAMES
#define FILM_CUSTOM_ICON_PICKER 0u          /* no card-film artwork on this body */
#define FILM_CUSTOM_ICON_Q 0u
#define FILM_HS_ROWS 0                     /* No X100VI highlight/shadow rows. */
#define FILM_TOE_ROWS 0                    /* No metered calibration. */

struct film_icon_name { const char *name; unsigned int picker, q; };
extern const struct film_icon_name film_icon_names[FILM_ICON_NAMES];
extern const unsigned int film_custom_icons[2];   /* card-film artwork: picker, Q (0 here) */
extern unsigned int film_children[2 * FILM_CHOICE_CAPACITY];

#endif
