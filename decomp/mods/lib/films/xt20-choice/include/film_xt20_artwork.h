/* film_xt20_artwork.h: the record words of an added film's rows (film_labels.generated.c,
 * struct xpp_menu_stock_label): icon, tile, badge.
 * - icon: the 36x36 picker icon (the I.Q. picker strip and the Fn list, record word 4);
 * - tile: the Q list's word 4 (80x48);
 * - badge: the I.Q. picker list's word 1 (150x42). The I.Q. FILM SIMULATION row value reads the
 *   selected added film's record through lib/menu-stock-choices' declared reader
 *   menu_row_info_shown_return. The Q screen's value tile keeps the like key's (PROVIA's) stock
 *   artwork: no Q artwork reader is declared on this body. */
#ifndef FILM_XT20_ARTWORK_H
#define FILM_XT20_ARTWORK_H

#include "film_xt20_icons.h"

#define FILM_XT20_ARTWORK(slug)                                                 \
    XPP_ICON_WORD(film_xt20_##slug##_picker_icon),                              \
    XPP_ICON_WORD(film_xt20_##slug##_q_icon),                                   \
    XPP_ICON_WORD(film_xt20_##slug##_badge_icon)

#endif
