#ifndef FM_GRAIN_AUTO_H
#define FM_GRAIN_AUTO_H

/* GRAIN EFFECT AUTO: a strength only, by the shot's ISO class
 * (whole stops, class 0 ISO 100). SIZE stays the menu's, so AUTO SMALL grains
 * with SMALL's pattern and AUTO LARGE with LARGE's (WEAK's soft taps). Each
 * entry is an X100VI level (WEAK 8, STRONG 16), so AUTO is entry / 8 times
 * WEAK at the same size and ISO. Nothing below
 * ISO 800; half of WEAK at 800, 5/8 at 1600, WEAK at 3200, 1.25 times WEAK
 * from 6400. AUTO is never weaker than WEAK from ISO 3200, where WEAK's own
 * strength falls with ISO, and its grain never lightens as ISO rises. */
static const unsigned char grain_auto_level[10] = {0, 0, 0, 4, 5, 8, 10, 10, 10, 10};

#endif
