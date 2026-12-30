#ifndef FM_LOOK_H
#define FM_LOOK_H

/* The body's current Focal theme: THEME and TEXT SIZE (FUJIMOD SET-UP >
 * APPEARANCE) over the app's base theme, with the color settings on top. */

#include "focal_look.h"

/* The theme for `place`, for this layout pass. Focal lays a screen out again
 * when its theme's address changes: a changed setting answers with another
 * address, an unchanged one with the same. UI thread only. */
const struct Focal_Theme *FM_Look_theme(enum Focal_LookPlace place);
/* TEXT SIZE, for what is sized outside the theme. */
unsigned int FM_Look_size(void);

/* The app's base theme (its artwork and geometry); Focal_Theme_x100vi without one. */
const struct Focal_Theme *FM_Look_base(void) __attribute__((weak));

#endif
