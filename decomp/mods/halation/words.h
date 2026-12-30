#ifndef FM_HALATION_WORDS_H
#define FM_HALATION_WORDS_H

/* What the rows of HALATION and MIST FILTER are called in the wording this
 * body's film effects use. */
#include "film_effects.h"

#if FM_FILM_EFFECTS_WORDING == FM_FILM_EFFECTS_NATIVE
#define HALATION_STRENGTH_WORD "HALATION"
#define HALATION_COLOR_WORD "COLOR"
#define HALATION_SIZE_WORD "SIZE"
#define MIST_TYPE_WORD "TYPE"
#define MIST_GRADE_WORD "MIST FILTER"
#elif FM_FILM_EFFECTS_WORDING == FM_FILM_EFFECTS_WHOLE
#define HALATION_STRENGTH_WORD "HALATION"
#define HALATION_COLOR_WORD "HALATION COLOR"
#define HALATION_SIZE_WORD "HALATION SIZE"
#define MIST_TYPE_WORD "MIST TYPE"
#define MIST_GRADE_WORD "MIST GRADE"
#else
#define HALATION_STRENGTH_WORD "STRENGTH"
#define HALATION_COLOR_WORD "COLOR"
#define HALATION_SIZE_WORD "SIZE"
#define MIST_TYPE_WORD "TYPE"
#define MIST_GRADE_WORD "GRADE"
#endif

/* The X-T20 menu offers three strengths and two colors; a saved choice it
 * does not offer still shows its name. */
#define HALATION_OFFERS_ALL (FM_FILM_EFFECTS_WORDING != FM_FILM_EFFECTS_NATIVE)

/* lib/halation's own light calls its smallest glow REALISTIC, the glow light
 * SMALL; both are stored as "realistic". */
#if FM_STILL_LIGHT_GLOW
#define HALATION_SMALL_WORD "SMALL"
#else
#define HALATION_SMALL_WORD "REALISTIC"
#endif

#endif
