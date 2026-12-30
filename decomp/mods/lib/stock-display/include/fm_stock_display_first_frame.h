#ifndef FM_STOCK_DISPLAY_FIRST_FRAME_H
#define FM_STOCK_DISPLAY_FIRST_FRAME_H

#include <stdbool.h>

/* For a mod whose saved setting changes what stock draws first: keep stock's
 * items off the display from FM_BootScreenOn until released, so the first item
 * shown is drawn with the saved settings. The hold ends by itself 2 s after
 * the first item it withheld. Release has stock draw again when it ends a
 * hold; without one it does nothing. */
bool FM_StockDisplay_firstFrameHolds(void); /* whether the body can hold it */
void FM_StockDisplay_firstFrameHold(void);
void FM_StockDisplay_firstFrameRelease(void);

#endif
