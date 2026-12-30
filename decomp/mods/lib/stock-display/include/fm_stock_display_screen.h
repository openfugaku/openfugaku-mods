#ifndef FM_STOCK_DISPLAY_SCREEN_H
#define FM_STOCK_DISPLAY_SCREEN_H

/* Drawing over stock's whole display, after stock: for a mod that puts a
 * screen of its own on a body whose display is drawn item by item. */

#include <stdint.h>

/* Stock has finished drawing a display update: every item of the current
 * screen went through the filter chain, or the screen drew none. Defined by
 * the one mod of a build that draws after stock; it runs on stock's display
 * task and draws with FM_StockDisplay_screenBox. It also runs while stock
 * shows its menus and playback, so the subscriber decides when it draws.
 * Stock keeps nothing of what is drawn here: draw again on every call. */
void FM_StockDisplay_updateEnd(void);

/* One flat box on the display stock is drawing, in that display's logical
 * units, over what stock has drawn so far in this display update. rgba has
 * red in the low byte and alpha in the high byte; stock blends with an alpha
 * of 0..100, so the alpha is rounded to a hundredth. A box that reaches past
 * the left or top edge is cut there; an empty or transparent box draws
 * nothing. Only from FM_StockDisplay_updateEnd or a filter. */
void FM_StockDisplay_screenBox(int left, int top, int width, int height, uint32_t rgba);

#endif
