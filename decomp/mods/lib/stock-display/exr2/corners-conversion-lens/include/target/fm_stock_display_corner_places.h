#ifndef FM_STOCK_DISPLAY_CORNER_PLACES_H
#define FM_STOCK_DISPLAY_CORNER_PLACES_H

/* X100T 1.11: the three items' stock places on its standard LCD shooting
 * display, from the drawn object lists of hud-layout's guides.
 *
 *   battery       30x14 at (609,444) in the bottom plate, as on the X70. Its
 *                 six sprites are not consecutive: 0xff00027f, 0xff000281,
 *                 0xff000284 (full, the one drawn in the emulator),
 *                 0xff000287 (charging), 0xff000288 (warning) and 0xff00028a
 *                 (empty) are the only 30x14 bitmaps between 0xff00027f and
 *                 0xff00028a in stock's bitmap catalog, so the range with the
 *                 30x14 box matches exactly these six.
 *   film icon     lib/films/picker/indicator.c's packet, 36x36 at (322,7)
 *                 (lib/films generate.py INDICATOR_ADMISSION)
 *   focal length  the body has no DIGITAL TELE-CONV.; its CONVERSION LENS
 *                 icon, 36x36 at (142,7), takes the focal length's corner:
 *                 0xff0002e8 for TELE, 0xff0002e9 for WIDE */
static inline int corner_item(unsigned int id, int x, int y, int width, int height)
{
    if (id >= 0xff00027fu && id <= 0xff00028au && x == 609 && y == 444 && width == 30 && height == 14)
        return CORNER_BATTERY;
    if (y != 7 || width != 36 || height != 36 || !id)
        return -1;
    if (x == 322)
        return CORNER_FILM;
    if (x == 142 && (id == 0xff0002e8u || id == 0xff0002e9u))
        return CORNER_FOCAL_LENGTH;
    return -1;
}

#endif
