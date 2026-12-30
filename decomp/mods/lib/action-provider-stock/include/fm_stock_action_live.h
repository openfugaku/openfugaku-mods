/* EXR II: a setting applied to the live image as stock's open menu does. */
#ifndef FM_STOCK_ACTION_LIVE_H
#define FM_STOCK_ACTION_LIVE_H

#include <stdbool.h>
#include <stdint.h>

/* finder_validate_avout_request (0x0100dbe4) applies the focused picker row
 * with ui_request_execution_1e_with_value(setting, key, 0xf000) before
 * ui_record_avout_dispatch_candidate (0x00f61ff0), which answers 0 when it
 * declines. A listener for that request finds the value in its record. */
#define FM_STOCK_ACTION_LIVE_APPLY_ORIGIN 0xf000

/* The only sender of a request that stock answers by drawing its menu
 * cursor's screen (tests/test_live_request.py). The caller has checked that no
 * change is pending. False when stock declines. */
bool FM_StockAction_liveRequest(unsigned int setting, uint32_t key);

/* Puts stock's menu cursor back to its power-on state when stock's menu is
 * closed. Call before any stock request that draws, or passes on, the menu the
 * cursor is in. */
void FM_StockAction_forgetClosedMenu(void);

#endif
