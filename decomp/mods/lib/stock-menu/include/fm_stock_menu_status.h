#ifndef FM_STOCK_MENU_STATUS_H
#define FM_STOCK_MENU_STATUS_H

/* A row's status (struct FM_StockMenuItem's `status`, fm_stock_menu.h) is
 * asked of stock at every read of the row, and stock answers by evaluating
 * the camera's settings: on X-Processor 5 a status costs thousands of
 * instructions, and an app that draws a page reads each row several times
 * for one frame.
 *
 * A caller that knows when the camera's state may have changed can have
 * the statuses kept between those moments. Nothing is kept until
 * FM_StockMenu_statusKeep is called; from then a status stock gave is given
 * again, without asking stock, until the next FM_StockMenu_statusNext or
 * one of this catalog's own writes (FM_StockMenu_aim,
 * FM_StockMenu_restoreMark).
 *
 * The caller's part: call FM_StockMenu_statusNext wherever something other
 * than this catalog may have changed what stock answers since the last
 * call (a change handed to stock, a message stock takes, an opening). A
 * body whose catalog keeps nothing defines neither function. */

#include <stdint.h>

/* The catalog that defines them names itself, so that its definitions are
 * not weak ones. */
#ifdef FM_STOCK_MENU_STATUS_DEFINED_HERE
#define FM_STOCK_MENU_STATUS_OPTIONAL
#else
#define FM_STOCK_MENU_STATUS_OPTIONAL __attribute__((weak))
#endif

void FM_StockMenu_statusKeep(void) FM_STOCK_MENU_STATUS_OPTIONAL;
void FM_StockMenu_statusNext(void) FM_STOCK_MENU_STATUS_OPTIONAL;

/* For checks and emulator runs: statuses asked of stock, and given from
 * what was kept. */
struct FM_StockMenuStatusCounts {
    uint32_t asked, kept, periods;
};
extern struct FM_StockMenuStatusCounts FM_StockMenu_statusCounts FM_STOCK_MENU_STATUS_OPTIONAL;

#endif
