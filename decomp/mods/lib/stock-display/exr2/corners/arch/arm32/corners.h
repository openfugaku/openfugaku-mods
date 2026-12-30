/* Which standard LCD shooting display packets move, and where (720x480 OSD
 * units). Pure functions, shared with the host test. */
#ifndef FM_STOCK_DISPLAY_EXR2_CORNERS_H
#define FM_STOCK_DISPLAY_EXR2_CORNERS_H

enum { CORNER_BATTERY, CORNER_FILM, CORNER_FOCAL_LENGTH, CORNER_ITEMS };

/* corner_item(id, x, y, width, height): the item a stock packet is on this body, or -1. */
#include <target/fm_stock_display_corner_places.h>

/* The targets are places on the LCD. */
#define LCD_WIDTH 720

struct corner { short x, y; };

/* Battery: top-right corner, centered in the 36-unit top row (y 7-43) and in
 * the right icon column (x 682-718), above the touch-screen button (y 60).
 * Film icon: bottom-right corner, centered on the bottom row (y 436-466),
 * in the right icon column. Focal length: directly above the film icon. */
static const struct corner corners[CORNER_ITEMS] = {
    [CORNER_BATTERY] = {685, 18},
    [CORNER_FILM] = {682, 433},
    [CORNER_FOCAL_LENGTH] = {682, 395},
};

#endif
