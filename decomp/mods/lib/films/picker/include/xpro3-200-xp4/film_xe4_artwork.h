/* film_xe4_artwork.h for the X-Pro3 2.00 (film_labels_xpro3.generated.h, struct xpp_menu_stock_label): the record words of an
 * added film's rows, as #2094's lib/films/xe4-choice's: icon (36x36 picker, word 4), tile (Q, 80x48), badge (150x42, I.Q. row
 * value and picker list, word 1), from lib/films/xt3-icons/xpro3-200-xp4. */
#ifndef FILM_XE4_ARTWORK_H
#define FILM_XE4_ARTWORK_H

#include "xpp_icons.h"

#ifdef XP4_FILMS_NO_ART
/* No added films' artwork (LUT-only films): the rows keep PROVIA's words (stock_rows.c writes no zero word). */
#define FILM_XE4_ARTWORK(slug) 0, 0, 0
#else
#include "film_xe4_icons.h"

#define FILM_XE4_ARTWORK(slug)                                                  \
    XPP_ICON_WORD(film_xe4_##slug##_picker_icon),                               \
    XPP_ICON_WORD(film_xe4_##slug##_q_icon),                                    \
    XPP_ICON_WORD(film_xe4_##slug##_badge_icon)

#endif

/* Card film rows (LUT films, lut_cards.c): rows 0..FILM_CARD_ART_ROWS-1 carry run-time icon slots
 * (film_lut_card_<k>_picker/_q/_badge, XPP_ICON_SLOT in lut_cards.c) that film_user_publish points at the row's
 * C<n> artwork (n = lut-films's film_lut_number[k]); rows past them keep PROVIA's words. */
#define FILM_CARD_ART_ROWS 7
#define FILM_CARD_SLOT_EXTERN(k) XPP_ICON_EXTERN(film_lut_card_##k##_picker); XPP_ICON_EXTERN(film_lut_card_##k##_q); \
    XPP_ICON_EXTERN(film_lut_card_##k##_badge);
FILM_CARD_SLOT_EXTERN(0) FILM_CARD_SLOT_EXTERN(1) FILM_CARD_SLOT_EXTERN(2) FILM_CARD_SLOT_EXTERN(3)
FILM_CARD_SLOT_EXTERN(4) FILM_CARD_SLOT_EXTERN(5) FILM_CARD_SLOT_EXTERN(6)
#undef FILM_CARD_SLOT_EXTERN
#define FILM_CARD_SLOT_WORDS(k) XPP_ICON_WORD(film_lut_card_##k##_picker), XPP_ICON_WORD(film_lut_card_##k##_q), \
    XPP_ICON_WORD(film_lut_card_##k##_badge)
#define FILM_CARD_ART_0 FILM_CARD_SLOT_WORDS(0)
#define FILM_CARD_ART_1 FILM_CARD_SLOT_WORDS(1)
#define FILM_CARD_ART_2 FILM_CARD_SLOT_WORDS(2)
#define FILM_CARD_ART_3 FILM_CARD_SLOT_WORDS(3)
#define FILM_CARD_ART_4 FILM_CARD_SLOT_WORDS(4)
#define FILM_CARD_ART_5 FILM_CARD_SLOT_WORDS(5)
#define FILM_CARD_ART_6 FILM_CARD_SLOT_WORDS(6)
#define FILM_CARD_ART_7 0, 0, 0
#define FILM_CARD_ART_8 0, 0, 0
#define FILM_CARD_ART_9 0, 0, 0
#define FILM_CARD_ARTWORK(k) FILM_CARD_ART_##k

#endif
