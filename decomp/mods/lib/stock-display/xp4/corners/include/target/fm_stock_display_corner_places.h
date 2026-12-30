#ifndef FM_STOCK_DISPLAY_CORNER_PLACES_H
#define FM_STOCK_DISPLAY_CORNER_PLACES_H

/* The UILIB screen of the pass being drawn, kept by lib/menu's screen draw hook (xp4/footer_hints.c). */
extern volatile unsigned int xp4_menu_drawn_screen;
#define FM_STOCK_DISPLAY_DRAWN_SCREEN xp4_menu_drawn_screen

/* X-S10 3.11: the standard LCD shooting display, UILIB screen 0x36, parts in its 720x480 layout.
 * Measured in the emulated X-S10 by instruction points on uilib_part_draw and uilib_screen_draw:
 * stock draws the battery 30x14 at (587,444) at the end of the bottom information bar, and the film simulation
 * 36x36 at (682,168) in the right column under the touch SHOT plate (670..720 x 20..130). The INFO display
 * (screen 0x62) draws its own battery at (590,11) and is not moved. The body has no digital focal length item.
 *
 * Only these parts are drawn at these boxes on screen 0x36, so the match is by screen, box and size; the resource
 * range is the whole icon space, as on the X100F, and covers every battery level and film icon.
 * The battery goes to the top right, left of the SHOT plate and right of the top row (which ends at x 628); the
 * film simulation to the bottom right corner, right of the information bar (which ends at x 618). */
#define XPP_STOCK_DISPLAY_CORNERS(X) \
    X(0x36, 30, 14, 587, 444, 634, 18, 0xff000000u, 0xff000fffu) \
    X(0x36, 36, 36, 682, 168, 682, 434, 0xff000000u, 0xff000fffu)

#endif
