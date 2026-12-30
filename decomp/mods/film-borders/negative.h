#ifndef FM_FILM_BORDERS_NEGATIVE_H
#define FM_FILM_BORDERS_NEGATIVE_H

#include "fm_still_border.h"

#if FM_STILL_HAS_NEGATIVE
/* 0 OFF, 1 ON. */
extern volatile int negative_enabled;
static inline bool Negative_on(void) { return negative_enabled == 1; }
#else
static inline bool Negative_on(void) { return false; }
#endif

#endif
