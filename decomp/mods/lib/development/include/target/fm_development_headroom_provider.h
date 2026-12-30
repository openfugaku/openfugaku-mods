#ifndef FM_DEVELOPMENT_HEADROOM_PROVIDER_H
#define FM_DEVELOPMENT_HEADROOM_PROVIDER_H

/* Some drives use the live register bank to encode movies. Keep the still
 * preference but suspend the transform and Fn toggle while they own it. */
#ifdef XPP_RAW_VIEW_MOVIE_DRIVE
int FM_Development_headroomAllowed(void);
#else
static inline int FM_Development_headroomAllowed(void) { return 1; }
#endif

/* What the headroom view puts in the live register `location` in place of
 * stock's value, supplied by the generation. Called while stock publishes a
 * register copy: no wait and no write. */
unsigned int FM_Development_headroomWord(unsigned int location, unsigned int stock);

#endif
