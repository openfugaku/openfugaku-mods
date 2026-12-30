#ifndef FILM_GEN_H
#define FILM_GEN_H
#include "film_xt30ii.h"

/* Shared film_sims.h declarations; the native stock-choice catalog owns UI. */
#define FILM_COUNT XT30II_FILM_COUNT
#define FILM_BUILTIN_RANGES(X) X(FILM_FIRST, FILM_COUNT)
#define FILM_USER_FIRST 200
#define FILM_USER_LAST 215
#define FILM_USER_CAPACITY XT30II_FILM_CARDS
#define FILM_STOCK_CHOICES 18
#define FILM_STATIC_CHOICES (FILM_STOCK_CHOICES + FILM_COUNT)
#define FILM_CHOICE_CAPACITY (FILM_STATIC_CHOICES + FILM_USER_CAPACITY)
#define FILM_MENU_COUNT 1
#define FILM_ICON_NAMES FILM_STATIC_CHOICES
#define FILM_SOURCE_COUNT FILM_ICON_NAMES
#define FILM_CUSTOM_ICON_PICKER 0u
#define FILM_CUSTOM_ICON_Q 0u
#define FILM_HS_ROWS 0
#define FILM_TOE_ROWS 0
struct film_icon_name { const char *name; unsigned int picker, q; };
extern const struct film_icon_name film_icon_names[FILM_ICON_NAMES];
extern unsigned int film_children[2 * FILM_CHOICE_CAPACITY];

#endif
