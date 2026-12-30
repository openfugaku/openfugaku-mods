#ifndef FM_STOCK_DISPLAY_CORNER_PLACES_H
#define FM_STOCK_DISPLAY_CORNER_PLACES_H

/* The items' places on the body, from its target header (XPP_STOCK_DISPLAY_CORNERS), and the screen
 * of the pass being drawn. A body whose places a part holds replaces this header (../../../xp4/corners). */
extern volatile unsigned short osd_current_screen;
#define FM_STOCK_DISPLAY_DRAWN_SCREEN osd_current_screen

#endif
