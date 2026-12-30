/* film_xe4_icons.h for the X-Pro3 2.00 (lib/films/xt3-icons/xpro3-200-xp4): the added films' list icons, kind 1 GVFF, declared by
 * the build's generated film_xpro3_icons.generated.c (generate.py), with #2094's lib/films/xe4-icons names:
 *   film_xe4_<slug>_picker_icon  36x36   I.Q. picker strip and Fn list (record word 4)
 *   film_xe4_<slug>_q_icon       80x48   Q tile
 *   film_xe4_<slug>_badge_icon   150x42  I.Q. menu row value, I.Q. picker list column (word 1)
 *   film_xe4_<slug>_info_icon    60x30   information screen FILM tile (rec_icon.c)
 *   film_xe4_submon_boxes[i]     176x176 SUB MONITOR film box of the i-th film, stock cdot glyph pixels (4 bits a pixel,
 *                                88 bytes a row) packed with LZ4 (lib/films/picker/xpro3-200-xp4 submon.c unpacks them)
 * No plate on this body. */
#ifndef FILM_XE4_ICONS_H
#define FILM_XE4_ICONS_H

#include "xpp_icons.h"

/* Every added film has its icons and a SUB MONITOR box, in key order: film-sims' nine, then KO's film sims' eight. */
#define FILM_XE4_BOXED(X) X(nostalgic_neg) X(reala_ace) X(leica_x) X(superia_400) X(portra_400) X(cinestill_800t) \
    X(kodak_gold_200) X(cinestill_800t_day) X(bleach_bypass) X(ko_gold) X(ko_ultramax) X(ko_e100) X(ko_portra) \
    X(ko_c200) X(ko_pro_400h) X(ko_100) X(ko_superia_x_tra)
#define FILM_XE4_BOXES 17
#define FILM_XE4_ICONS(X) FILM_XE4_BOXED(X)

#define FILM_XE4_ICON_EXTERN(slug)                                              \
    XPP_ICON_EXTERN(film_xe4_##slug##_picker_icon);                             \
    XPP_ICON_EXTERN(film_xe4_##slug##_q_icon);                                  \
    XPP_ICON_EXTERN(film_xe4_##slug##_badge_icon);                                  XPP_ICON_EXTERN(film_xe4_##slug##_info_icon);
FILM_XE4_ICONS(FILM_XE4_ICON_EXTERN)
#undef FILM_XE4_ICON_EXTERN

#define FILM_XE4_SUBMON_BYTES (88 * 176)
struct film_xe4_submon_box { const unsigned char *lz4; unsigned int size; };
extern const struct film_xe4_submon_box film_xe4_submon_boxes[FILM_XE4_BOXES];

/* The LUT film rows' artwork (lut_cards.c, rec_icon.c): data only, film_lut_c<n>_<style>_gvff for n 1..7, the
 * icon C<n> in each list size and the 60x30 info tile. lut_cards.c's run-time icon slots point at it. */
#define FILM_LUT_ART_NUMBERS 7
#define FILM_LUT_ART_EXTERN(n) extern const unsigned char film_lut_c##n##_picker_gvff[], film_lut_c##n##_q_gvff[], \
    film_lut_c##n##_badge_gvff[], film_lut_c##n##_info_gvff[];
FILM_LUT_ART_EXTERN(1) FILM_LUT_ART_EXTERN(2) FILM_LUT_ART_EXTERN(3) FILM_LUT_ART_EXTERN(4) FILM_LUT_ART_EXTERN(5)
FILM_LUT_ART_EXTERN(6) FILM_LUT_ART_EXTERN(7)
#undef FILM_LUT_ART_EXTERN

#endif
