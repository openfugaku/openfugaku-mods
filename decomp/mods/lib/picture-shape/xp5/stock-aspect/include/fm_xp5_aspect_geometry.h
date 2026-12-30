/* Pure arithmetic of the still ratios X-E5 stock does not offer: the stock
 * aspect code that carries each one, the crop it gives a stock still size and
 * the live-view record it gives a display. No firmware address, no I/O.
 *
 * The borrowed-code approach and the live-view record layout follow the X-E5
 * capture backend of pull request #1874. */
#ifndef FM_XP5_ASPECT_GEOMETRY_H
#define FM_XP5_ASPECT_GEOMETRY_H

#include <stdint.h>

/* Still aspect codes, as ui_aspect_apply takes them and as the columns of
 * stock's crop tables. */
enum {
    FM_STOCK_ASPECT_4_3 = 0,
    FM_STOCK_ASPECT_3_2 = 1,
    FM_STOCK_ASPECT_16_9 = 2,
    FM_STOCK_ASPECT_1_1 = 3,
    FM_STOCK_ASPECT_65_24 = 4, /* stock ships it without crop sizes */
    FM_STOCK_ASPECT_5_4 = 5,
    FM_STOCK_ASPECT_7_6 = 6,   /* live view only: no crop sizes either */
};

enum { FM_STOCK_VIEW_WORDS = 14 };

/* The code of a ratio X-E5 stock offers itself, -1 for any other ratio. */
int FM_Xp5Aspect_native(const unsigned short ratio[2]);
/* The code that carries a ratio: its own where the firmware has one with
 * display records (the offered ratios and 7:6), else the borrowed 65:24. */
unsigned int FM_Xp5Aspect_code(const unsigned short ratio[2]);
/* The offered ratio whose crop holds the whole of `ratio`'s: the buffer sizes
 * and display records of an added ratio start from it. */
unsigned int FM_Xp5Aspect_enclosing(const unsigned short ratio[2]);
/* The centered crop of a stock 3:2 size. Sides stay multiples of 16 (width)
 * and 8 (height), as stock's own sizes are. */
void FM_Xp5Aspect_crop(const unsigned short ratio[2], const uint32_t base[2], uint32_t out[2]);
/* The live-view record of `ratio` inside the picture of `frame`. */
void FM_Xp5Aspect_view(const unsigned short ratio[2], const uint32_t frame[FM_STOCK_VIEW_WORDS],
                         uint32_t out[FM_STOCK_VIEW_WORDS]);

/* The catalog ratio for an aspect code, or null for an unknown code. */
const unsigned short *FM_Xp5Aspect_ratioForCode(unsigned int code);

#endif
