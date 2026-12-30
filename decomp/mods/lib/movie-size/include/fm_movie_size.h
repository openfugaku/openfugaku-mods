/* Movie sizes a feature adds to stock's MOVIE MODE list. */
#pragma once

/* Frame rates, as bits. */
#define FM_MOVIE_RATE_23_98 0x01
#define FM_MOVIE_RATE_24 0x02
#define FM_MOVIE_RATE_25 0x04
#define FM_MOVIE_RATE_29_97 0x08
#define FM_MOVIE_RATE_50 0x10
#define FM_MOVIE_RATE_59_94 0x20
#define FM_MOVIE_RATES_TO_29_97 \
    (FM_MOVIE_RATE_23_98 | FM_MOVIE_RATE_24 | FM_MOVIE_RATE_25 | FM_MOVIE_RATE_29_97)

#ifndef __ASSEMBLER__
#include <stdint.h>

#include "fm_event.h"

/* One size a feature asks for. The implementation records the sizes its
 * camera can produce and keeps the stock ids their rows use; a size it does
 * not know gets no row, and a rate it cannot record is not offered. Pictures
 * are GVFF; null keeps stock's. */
struct FM_MovieSize {
    uint16_t width, height;
    uint8_t rates;                      /* FM_MOVIE_RATE_* */
    const uint16_t *title;              /* the row, such as "3072 x 2048" */
    const uint16_t *name;               /* the short name, such as "3K 3:2" */
    const void *value_icon, *list_icon, *quick_icon;
    const void *badge, *small_badge;    /* live view, while the size is set */
};

/* The implementation asks once at start-up, before stock restores its saved
 * settings. A subscriber adds each of its sizes, in the order the rows list;
 * the size and what it points at stay valid. */
struct FM_MovieSizesAsked { void (*add)(const struct FM_MovieSize *size); };
FM_EVENT(FM_MovieSizesAsked, FM_EVENT_PROVIDER_STARTUP, "boot", 0, 0);

/* The width of the 3:2 size the camera is set to, 0 for any other. */
uint32_t FM_MovieSize_selectedWidth(void);
#endif
