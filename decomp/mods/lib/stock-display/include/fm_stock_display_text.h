#ifndef FM_STOCK_DISPLAY_TEXT_H
#define FM_STOCK_DISPLAY_TEXT_H

/* One line of stock's own text over stock's display, white with a black
 * shadow and no plate, so the picture stays visible around it. center and
 * top are in a 720 x 480 display, scaled to the one stock is drawing. Call it
 * in every pass of lib/menu/screen-overlays that should show the line, and
 * keep text unchanged until the pass ends. Printable ASCII. */
void FM_StockDisplay_text(const char *text, int center, int top);

#endif
