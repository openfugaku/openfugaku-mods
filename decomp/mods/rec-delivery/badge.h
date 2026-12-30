#ifndef FM_REC_BADGE_H
#define FM_REC_BADGE_H
#include "indicator.h"

#define FM_REC_BADGE_WIDTH 56u
#define FM_REC_WARNING_WIDTH 96u
#define FM_REC_WARNING_HEIGHT 14u
#define FM_REC_BADGE_HEIGHT 24u

/* Both shapes fit the original double buffer. */
_Static_assert(FM_REC_WARNING_WIDTH * FM_REC_WARNING_HEIGHT <= FM_REC_BADGE_WIDTH * FM_REC_BADGE_HEIGHT,
               "REC warning exceeds badge surface");

/* Writes compact, straight-alpha A,B,G,R rows and returns width. */
unsigned FM_RecBadge_render(unsigned *pixels, enum FM_RecIndicatorPhase phase,
                            unsigned queued, unsigned eighths);
#endif
