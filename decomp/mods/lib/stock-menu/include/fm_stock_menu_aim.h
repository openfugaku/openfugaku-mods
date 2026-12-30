#ifndef FM_STOCK_MENU_AIM_H
#define FM_STOCK_MENU_AIM_H

/* Stock's own menu, opened at a row, where a body's catalog can say it (the
 * X-Processor 5 catalog). For a row whose screen stock draws itself (DATE/
 * TIME, TONE CURVE, FLASH FUNCTION SETTING) or that runs a command of
 * stock's (FORMAT), a menu of the project's own hands the user to stock's
 * menu with the cursor on that row, and the user goes on in stock's menu.
 *
 * Stock remembers where its menu was left: on X-Processor 5 a few stored
 * settings of its own, read each time its menu opens (the tab and the row
 * on it; for SET UP the page and the row on that page; for NETWORK/USB
 * SETTING the row). Between openings the position is stock's table of each
 * page's remembered row, and the settings hold an older one until stock's
 * own save routine copies the table into them. FM_StockMenu_aim runs that
 * routine, so the position as it is now is what `before` takes, then
 * writes the settings for a row with stock's own store, the call stock's
 * save makes. Nothing is opened here: the next opening of stock's menu
 * (stock's MENU/OK at the shooting display,
 * FM_Input_keyToStock(FM_InputKey_MENU_OK)) comes up with the cursor on
 * the row. Stock keeps the position as its own from
 * then on: the user's walk in stock's menu moves it as usual.
 *
 * Which rows stock can be opened at:
 *
 * - a row of a tab of the menu of the camera's mode (the shooting menu
 *   while the camera takes stills, the movie menu while it records movies,
 *   FM_StockMenu_modeRoot);
 * - a row of NETWORK/USB SETTING, in either mode;
 * - a row of a page SET UP's rows open (SET UP > USER SETTING > DATE/TIME),
 *   in either mode, where stock keeps a number for that page. SET UP's own
 *   rows are not: with SET UP remembered stock's menu opens inside a page
 *   of SET UP.
 *
 * Any other row is reached through a row that can be opened: a row of a
 * page below a tab (SHOOTING SETTING > AE BKT SETTING > ...) through the
 * tab's row that opens its page. MY MENU, the playback menu and rows stock
 * dims or leaves out now are not. FM_StockMenu_aimRow names the row the
 * cursor can stand on for a row.
 *
 * All calls on stock's UI task. Answers: 1 done, 0 not for this row or
 * body, FM_STOCK_MENU_AIM_BUSY when stock's shooting display is not at
 * rest (stock's screen state is not the shooting display's: playback,
 * stock's own menu or Q menu, a screen stock opened over the shooting
 * display such as FOCUS AREA's; nothing was written), -1 for a null
 * argument. Stock reads the position only while it opens its menu. A menu
 * of the project's own drawn over the shooting display leaves stock at
 * rest, so the call is made while that menu is still open. */

#include "fm_stock_menu.h"

#define FM_STOCK_MENU_AIM_BUSY (-2)

/* What stock remembers: the body's words, in the body's order. */
#define FM_STOCK_MENU_MARK_WORDS 8u
struct FM_StockMenuMark {
    unsigned int count;
    unsigned int words[FM_STOCK_MENU_MARK_WORDS];
};

/* The row stock's menu can be opened at for `row`: `row` itself, or the
 * nearest row above it that opens the page it is on (1). 0 when none can
 * (MY MENU, the playback menu, the other mode's menu, a row stock dims or
 * leaves out now, a row the catalog does not name). */
int FM_StockMenu_aimRow(FM_StockMenuRow row, FM_StockMenuRow *at);

/* What stock remembers now. 1, 0 when the body does not say. */
int FM_StockMenu_mark(struct FM_StockMenuMark *mark);

/* Has stock's menu open next with the cursor on `row`, a row
 * FM_StockMenu_aimRow answers for itself. `before` (may be null) takes what
 * stock remembered, for FM_StockMenu_restoreMark. 1 written; 0 not a row
 * stock can be opened at (nothing written); FM_STOCK_MENU_AIM_BUSY. */
int FM_StockMenu_aim(FM_StockMenuRow row, struct FM_StockMenuMark *before);

/* Puts back what FM_StockMenu_mark or FM_StockMenu_aim read, by the same
 * store, once the user is back at the shooting display (stock reads the
 * position when its menu opens; a MENU/OK still queued would read the
 * restored one). Stock's next menu opens where the user had left it before
 * the handoff, except for a page whose row stock had never remembered
 * (a word that was 0): that page keeps the handoff's row. 1; 0 for a mark
 * of another body (count differs); FM_STOCK_MENU_AIM_BUSY when not at
 * rest. */
int FM_StockMenu_restoreMark(const struct FM_StockMenuMark *mark);

#endif
