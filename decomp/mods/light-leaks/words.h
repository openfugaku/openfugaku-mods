#ifndef FM_LIGHT_LEAKS_WORDS_H
#define FM_LIGHT_LEAKS_WORDS_H

/* What LIGHT LEAKS' rows and choices are called, in the wording this body's
 * film effects use, and which levels are offered. */
#include "film_effects.h"
#include "fm_action.h"
#include "x70_light_leaks.h"

#if FM_FILM_EFFECTS_WORDING == FM_FILM_EFFECTS_NATIVE
#define PAGE_WORD "LIGHT LEAK"
#define LEVEL_WORD "LIGHT LEAK"
#define COLOR_WORD "COLOR"
#define EXPIRED_WORD FM_N("AGED FILM")
#define RANDOM_WORD "PLACEMENT"
#define SUBTLE_WORD "WEAK"
#define MID_WORD "MEDIUM"
#define STRONG_WORD "STRONG"
#define DRAWN_WORD "RANDOM"
#define PLAIN_WORD "FIXED"
#elif FM_FILM_EFFECTS_WORDING == FM_FILM_EFFECTS_WHOLE
#define PAGE_WORD "LIGHT LEAKS"
#define LEVEL_WORD "LEAKS"
#define COLOR_WORD "LEAK COLOR"
#define EXPIRED_WORD FM_N("EXPIRED FILM")
#define RANDOM_WORD "RANDOM LEAKS"
#define SUBTLE_WORD "LOW"
#define MID_WORD "MID"
#define STRONG_WORD "HIGH"
#define DRAWN_WORD "ON"
#define PLAIN_WORD "OFF"
#else
#define PAGE_WORD "LIGHT LEAKS"
#define LEVEL_WORD "LEAKS"
#define COLOR_WORD "COLOR"
#define EXPIRED_WORD FM_N("EXPIRED")
#define RANDOM_WORD "RANDOM"
#define SUBTLE_WORD "SUBTLE"
#define MID_WORD "MEDIUM"
#define STRONG_WORD "STRONG"
#define DRAWN_WORD "ON"
#define PLAIN_WORD "OFF"
#endif

/* The X-T20 menu offers three levels; a saved MEDIUM still shows its name. */
#define OFFERS_MID (X70_LEAK_RANDOM_MODEL && FM_FILM_EFFECTS_WORDING != FM_FILM_EFFECTS_NATIVE)

#endif
