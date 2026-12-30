/* A body whose shooting display is not read as items: nothing filters or collects them. Features
 * draw through lib/screen's overlay there. */
#include "../../include/fm_stock_display.h"

void FM_StockDisplay_next(void *packet, const struct FM_StockDisplayChain *next) { (void)packet; (void)next; }
void FM_StockDisplay_draw(void *packet) { (void)packet; }
