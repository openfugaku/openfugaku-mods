#include "fm_stock_display.h"

/* The fixture shares runtime builds with mods that draw real canvas packets,
 * so only a rewritten first word is handed down the chain: every other packet
 * forwards the caller's pointer instead of a four-byte stack copy. */
static void first(void *packet, const struct FM_StockDisplayChain *next)
{
    unsigned int copy = *(unsigned int *)packet;
    if (copy == 20) {
        unsigned int nested = 11;
        FM_StockDisplay_draw(&nested);
    }
    if (copy == 11) {
        unsigned int rewritten = 12;
        FM_StockDisplay_next(&rewritten, next);
        return;
    }
    FM_StockDisplay_next(packet, next);
}
FM_STOCK_DISPLAY_FILTER(100, first);

static void second(void *packet, const struct FM_StockDisplayChain *next)
{
    unsigned int copy = *(unsigned int *)packet;
    if (copy == 12) {
        unsigned int rewritten = 13;
        FM_StockDisplay_next(&rewritten, next);
        return;
    }
    FM_StockDisplay_next(packet, next);
}
FM_STOCK_DISPLAY_FILTER(200, second);
