#ifndef FILM_XT30II_ARTWORK_H
#define FILM_XT30II_ARTWORK_H

/* The three donor icons have the native XP4 picker/Q/badge dimensions.
 * REALA/Nostalgic artwork is X100VI's; Neutral is the X-T4 canister cut. */
#include "film_xt4_icons.h"
#define FILM_XT30II_ARTWORK(slug) \
    XPP_ICON_WORD(film_xt4_##slug##_picker_icon), \
    XPP_ICON_WORD(film_xt4_##slug##_q_icon), \
    XPP_ICON_WORD(film_xt4_##slug##_badge_icon)

#endif
