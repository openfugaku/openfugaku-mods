/* film_xt3_icons.h: the X-T3 film artwork (lib/films/xt3-icons), in the stock icon format
 * (lib/xpp-icons records, kind 1 GVFF). Each slug has three icons, declared by the build's
 * generated film_xt3_icons.generated.c (generate.py):
 *   film_xt3_<slug>_picker_icon  36x36   I.Q. picker strip and Fn list (record word 4)
 *   film_xt3_<slug>_q_icon       80x48   Q tile
 *   film_xt3_<slug>_badge_icon   150x42  I.Q. menu row value, I.Q. picker list column (word 1)
 * XPP_ICON_WORD(film_xt3_<slug>_<style>_icon) is the icon's ID word. */
#ifndef FILM_XT3_ICONS_H
#define FILM_XT3_ICONS_H

#include "xpp_icons.h"

/* X(slug): the added films in recipe order; generate.py writes the same slugs (SLUGS). */
#define FILM_XT3_ICONS(X) X(classic_neg) X(bleach_bypass) X(nostalgic_neg) X(reala_ace) X(neutral)

/* The Q icons' GVFF data (generate.py DATA_STYLES) is const and lies in this section,
 * X70_CODE_RODATA's: the SD card builder links it into the mod region's read-only data. The
 * picker and badge data are ordinary read-only data, which the X-T3 links into its data region;
 * the split keeps room in both regions. */
#define FILM_XT3_ICONS_DATA_SECTION ".x70mod.code_rodata.film_xt3_icons"

#define FILM_XT3_ICON_EXTERN(slug)                                              \
    XPP_ICON_EXTERN(film_xt3_##slug##_picker_icon);                             \
    XPP_ICON_EXTERN(film_xt3_##slug##_q_icon);                                  \
    XPP_ICON_EXTERN(film_xt3_##slug##_badge_icon);
FILM_XT3_ICONS(FILM_XT3_ICON_EXTERN)
#undef FILM_XT3_ICON_EXTERN

#endif
