#ifndef FM_STOCK_DISPLAY_GUIDE_H
#define FM_STOCK_DISPLAY_GUIDE_H

#include <stdint.h>

/* The empty cell above EXIT in the guide of stock's MULTIPLE EXPOSURE review
 * page. draw runs on stock's display task each time stock has drawn the guide
 * and the cell is empty; FM_StockDisplay_guideLabel then draws a label there
 * with the font and fit of stock's NEXT label, whose text stock's catalog
 * answers for `label` while it draws. Call once, at boot. */
struct FM_StockDisplayGuideCell {
    uint32_t label;
    int column;
    const void *next;
};
typedef void (*FM_StockDisplayGuideDraw)(const struct FM_StockDisplayGuideCell *cell);
void FM_StockDisplay_reviewGuide(FM_StockDisplayGuideDraw draw);
void FM_StockDisplay_guideLabel(const struct FM_StockDisplayGuideCell *cell);

#endif
