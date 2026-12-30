/* film_xt4_icons.h: the X-T4 film artwork (lib/films/xt4-icons), in the stock icon format
 * (lib/xpp-icons records, kind 1 GVFF). Each slug has three icons, declared by the build's
 * generated film_xt4_icons.generated.c (generate.py):
 *   film_xt4_<slug>_picker_icon  36x36   I.Q. picker strip and Fn list (record word 4)
 *   film_xt4_<slug>_q_icon       80x48   Q list
 *   film_xt4_<slug>_badge_icon   150x42  I.Q. picker list column (word 1)
 * XPP_ICON_WORD(film_xt4_<slug>_<style>_icon) is the icon's ID word. */
#ifndef FILM_XT4_ICONS_H
#define FILM_XT4_ICONS_H

#include "xpp_icons.h"

/* X(slug): the added films in recipe order; generate.py writes the same slugs (SLUGS). */
#define FILM_XT4_ICONS(X) X(nostalgic_neg) X(reala_ace) X(neutral) X(positive_film)

/* The Q and badge icons' GVFF data (generate.py DATA_STYLES) lie in the data region
 * (located-0-data), as on the X-T3; the records and the picker data stay in the mod region. */
#define FILM_XT4_ICONS_DATA_SECTION ".x70mod.data_region.film_xt4_icons"

#define FILM_XT4_ICON_EXTERN(slug)                                              \
    XPP_ICON_EXTERN(film_xt4_##slug##_picker_icon);                             \
    XPP_ICON_EXTERN(film_xt4_##slug##_q_icon);                                  \
    XPP_ICON_EXTERN(film_xt4_##slug##_badge_icon);
FILM_XT4_ICONS(FILM_XT4_ICON_EXTERN)
#undef FILM_XT4_ICON_EXTERN

#endif
