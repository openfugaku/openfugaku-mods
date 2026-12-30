#ifndef FM_STOCK_DISPLAY_CORNER_PLACES_H
#define FM_STOCK_DISPLAY_CORNER_PLACES_H

/* The three items' stock places on the X70 1.10, shared by the X-E2 4.11,
 * X-E2S 1.11 and X-T10 1.31. A body with other places selects a part that
 * replaces this header (../../../corners-conversion-lens).
 *
 *   battery              stock's sprites (full .. empty, blinking and
 *                        charging), state_sprites_01a4f770 and its siblings:
 *                        30x14 at (609,444) in the bottom plate
 *   film icon            lib/films/picker/indicator.c's packet, 36x36 at (32,7)
 *   digital focal length stock's 35mm/50mm sprite (and the WIDE CONVERSION
 *                        LENS variants), 36x36 at (70,7) */
static inline int corner_item(unsigned int id, int x, int y, int width, int height)
{
    if (id >= 0xff000075u && id <= 0xff00007au && x == 609 && y == 444)
        return CORNER_BATTERY;
    if (y != 7 || width != 36 || height != 36 || !id)
        return -1;
    if (x == 32)
        return CORNER_FILM;
    if (x == 70)
        return CORNER_FOCAL_LENGTH;
    return -1;
}

#endif
