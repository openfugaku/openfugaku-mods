/* film_xt3_artwork.h: the record words of an added film's rows (film_labels.generated.c,
 * struct xpp_menu_stock_label): icon, tile, badge.
 * - icon: the 36x36 picker icon (the I.Q. picker strip and the Fn list, record word 4);
 * - tile: the Q list's word 4, the Q tile (80x48);
 * - badge: the I.Q. picker list's word 1 (150x42).
 * The Q tile and the I.Q. FILM SIMULATION row value read the selected added film's record
 * through lib/menu-stock-choices' xt3-511/value_readers.c. */
#ifndef FILM_XT3_ARTWORK_H
#define FILM_XT3_ARTWORK_H

#include "film_xt3_icons.h"

#define FILM_XT3_ARTWORK(slug)                                                  \
    XPP_ICON_WORD(film_xt3_##slug##_picker_icon),                               \
    XPP_ICON_WORD(film_xt3_##slug##_q_icon),                                    \
    XPP_ICON_WORD(film_xt3_##slug##_badge_icon)

#endif
