#ifndef FM_STOCK_FRAMING_GUIDE_ROWS_H
#define FM_STOCK_FRAMING_GUIDE_ROWS_H

/* Bodies whose stock FRAMING GUIDELINE lists take a feature's guides as rows below stock's. */
#include <stdbool.h>
#include "fm_stock_settings.h"

/* The added guides, in the list's order: golden ratio, the golden spiral at the bottom left,
 * bottom right, top left and top right, dynamic symmetry. */
enum { FM_STOCK_FRAMING_GUIDE_ROWS = 6 };
struct FM_StockFramingGuideRowsOwner {
    int (*selected)(void);     /* the added guide in force, from 0, or -1 for stock's */
    void (*choose)(int added); /* the user chose a row: an added guide, or -1 for one of stock's */
};
/* While the camera starts: list the added guides; false when the lists refuse them. */
bool FM_StockFramingGuideRows_add(const struct FM_StockFramingGuideRowsOwner *owner);
/* The owner changed the guide elsewhere: a list on screen and the custom settings follow. */
void FM_StockFramingGuideRows_changed(void);
/* UI task: choose one of stock's guides; false when stock refuses it now. */
bool FM_StockFramingGuideRows_commit(enum FM_FramingGuide guide);

#endif
