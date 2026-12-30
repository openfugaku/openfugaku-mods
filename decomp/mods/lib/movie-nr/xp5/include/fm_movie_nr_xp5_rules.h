/* The two decisions of the X-Processor 5 hooks, over values read from stock. */
#pragma once
#include <stdbool.h>

/* The IQ builder's movie classes. */
#define FM_MOVIE_NR_XP5_FIRST_CLASS 2u
#define FM_MOVIE_NR_XP5_LAST_CLASS 6u

/* Which IQ builds may be changed. Only the ISP IQ builder's movie classes: the
 * Mvrec caller derives further values from subblock 0, and neutral values
 * there turn the live view grey. */
static inline bool FM_MovieNrXp5_changes(unsigned int movieClass, bool fromIqBuilder)
{
    return fromIqBuilder && movieClass >= FM_MOVIE_NR_XP5_FIRST_CLASS
           && movieClass <= FM_MOVIE_NR_XP5_LAST_CLASS;
}
