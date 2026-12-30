#ifndef FM_FILM_BORDERS_WORDS_H
#define FM_FILM_BORDERS_WORDS_H

/* What the rows of FILM BORDERS and NEGATIVE are called in the wording this
 * body's film effects use. */
#include "film_effects.h"

#if FM_FILM_EFFECTS_WORDING == FM_FILM_EFFECTS_NATIVE
#define BORDERS_PAGE_WORD "FILM FRAME"
#define BORDERS_WORD "FILM FRAME"
#define STYLE_WORD "STYLE"
#define NEGATIVE_WORD "NEGATIVE IMAGE"
#elif FM_FILM_EFFECTS_WORDING == FM_FILM_EFFECTS_WHOLE
#define BORDERS_PAGE_WORD "FILM BORDERS"
#define BORDERS_WORD "BORDERS"
#define STYLE_WORD "BORDER STYLE"
#define NEGATIVE_WORD "NEGATIVE IMAGE"
#else
#define BORDERS_PAGE_WORD "FILM BORDERS"
#define BORDERS_WORD "BORDERS"
#define STYLE_WORD "STYLE"
#define NEGATIVE_WORD "NEGATIVE"
#endif

/* NEGATIVE follows FILM BORDERS where the effects are pages, and the effects'
 * rows where they are not. */
#if FM_FILM_EFFECTS_PAGES
#define NEGATIVE_ORDER 13
#else
#define NEGATIVE_ORDER 352
#endif

#endif
