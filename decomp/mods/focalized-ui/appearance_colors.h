#ifndef FOCALIZED_APPEARANCE_COLORS_H
#define FOCALIZED_APPEARANCE_COLORS_H

#include "focal_components.h"

/* REC, SET-UP, PLAY and BACKGROUND COLOR as stored (fujimod_setup_appearance.h). */
struct Focalized_ColorSettings {
    int rec, setup, play, background;
};

/* A gray under BACKGROUND COLOR, tinted at its own value; GRAY and BLACK keep it. */
Clay_Color Focalized_tint(Clay_Color gray, int background);

/* The color settings over `base`, for every body. A color left at its default
 * keeps the base's own accent and strip. theme->grouped_menu holds the
 * untinted menu style; theme->group and theme->disclosure take its colors.
 * `base` may be `theme` itself. */
void Focalized_applyColors(struct Focal_Theme *theme, const struct Focal_Theme *base,
                           const struct Focalized_ColorSettings *chosen);

#endif
