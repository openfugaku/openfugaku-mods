/* The X-Processor 5 filter chain for the generation's parts: the interface
 * (fm_stock_display.h) declares these and chain.S defines them. A part that
 * hooks the stock draw or sends records of its own includes this header,
 * which is what links it against the chain. */
#ifndef FM_STOCK_DISPLAY_XP5_CHAIN_H
#define FM_STOCK_DISPLAY_XP5_CHAIN_H

struct FM_StockDisplayChain;

/* A new draw through every filter: the widget draw entry hook, and a part's
 * own record. */
void FM_StockDisplay_draw(void *packet);

/* Continue with the filters after the caller's. */
void FM_StockDisplay_next(void *packet, const struct FM_StockDisplayChain *next);

#endif
