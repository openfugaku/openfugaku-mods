#ifndef FM_STILL_XPP_STOCK_H
#define FM_STILL_XPP_STOCK_H

#include "xpp_still_picture.h"
#include "xpp_still.h"

typedef struct {
    const struct xpp_still_plane *plane;
    unsigned char *arena;
    unsigned int arena_bytes, strip_rows;
    int (*check_slice)(void);
    void (*maintain)(const struct xpp_still_plane *, unsigned int, unsigned int, int);
} FM_StillXppStock;

FM_StillResult FM_StillXppRunStock(FM_StillXppStock *, FM_StillEntry *, const void *settings,
                                  const FM_StillShot *, bool supports_conversion,
                                  unsigned int *walks, volatile unsigned int *permuted);

#endif
