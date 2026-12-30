#ifndef FM_STOCK_DISPLAY_NOTES_H
#define FM_STOCK_DISPLAY_NOTES_H

#include <stdbool.h>

/* A feature's own words over stock's shooting display, white on a dark plate:
 * a counter at the right, just below stock's top row, and a notice centered
 * under it. Both are off the places of stock's own symbols, in the viewfinder
 * and on the rear screen, and shown in shooting mode with no menu open.
 *
 * The characters are capitals, digits, the space and the colon. EXR II draws
 * them from a sheet that holds the ones in use: add a missing one to
 * exr2/notes/render_assets.py. */
struct FM_StockDisplayNotes {
    char counter[12];       /* "" for none */
    bool counts_film;       /* the counter counts exposures: a display with the picture for it draws a film roll beside it */
    char notice[40];        /* "" for none */
};

/* read fills *out, which it gets cleared, each time stock draws its display,
 * on stock's display task: it must not wait. Call once, at boot; one reader,
 * and it stays. 0, or negative when it was not taken. */
int FM_StockDisplay_showNotes(void (*read)(struct FM_StockDisplayNotes *out));

/* What read answers has changed: stock draws its shooting display again. Any
 * task. */
void FM_StockDisplay_notesChanged(void);

#endif
