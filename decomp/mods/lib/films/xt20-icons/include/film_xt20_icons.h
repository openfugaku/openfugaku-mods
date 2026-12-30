/* film_xt20_icons.h: the X-T20 film artwork (lib/films/xt20-icons), in the stock icon format
 * (lib/xpp-icons records, kind 1 GVFF). Each slug has three icons, declared by the build's
 * generated film_xt20_icons.generated.c (generate.py):
 *   film_xt20_<slug>_picker_icon  36x36   I.Q. picker strip and Fn list (record word 4)
 *   film_xt20_<slug>_q_icon       80x48   Q list (record word 4)
 *   film_xt20_<slug>_badge_icon   150x42  I.Q. picker list column, I.Q. menu row value (word 1)
 * XPP_ICON_WORD(film_xt20_<slug>_<style>_icon) is the icon's ID word. */
#ifndef FILM_XT20_ICONS_H
#define FILM_XT20_ICONS_H

#include "xpp_icons.h"

/* X(slug): the added films in recipe order; generate.py writes the same slugs (SLUGS). */
#define FILM_XT20_ICONS(X) X(eterna) X(classic_neg) X(bleach_bypass) X(nostalgic_neg) X(reala_ace) X(neutral) X(leica_x)

/* The section a style's GVFF data would take in the X-T20's data region (target "data_region":
 * located-1) if generate.py DATA_STYLES named it. It names none: the data and the records stay
 * in the mod region. */
#define FILM_XT20_ICONS_DATA_SECTION ".x70mod.data_region.film_xt20_icons"

#define FILM_XT20_ICON_EXTERN(slug)                                             \
    XPP_ICON_EXTERN(film_xt20_##slug##_picker_icon);                            \
    XPP_ICON_EXTERN(film_xt20_##slug##_q_icon);                                 \
    XPP_ICON_EXTERN(film_xt20_##slug##_badge_icon);
FILM_XT20_ICONS(FILM_XT20_ICON_EXTERN)
#undef FILM_XT20_ICON_EXTERN

#endif
