#ifndef FM_STOCK_DISPLAY_SEQUENCE_H
#define FM_STOCK_DISPLAY_SEQUENCE_H

#include <stdbool.h>
#include <stdint.h>

/* Show a sequence of a feature's own on stock's shooting display: its icon
 * and value in place of stock's MULTIPLE EXPOSURE icon, its progress while it
 * runs, the owner's shutter speed although each frame is shorter, and that
 * speed in stock's red while the sequence cannot use it. */
struct FM_StockDisplaySequence {
    char value[8];
    char progress[24];   /* empty: not running */
    unsigned int frames; /* taken so far */
};
/* shown, refused and read are asked on stock's display task. icon names
 * 40x30 artwork. One sequence; it stays. */
void FM_StockDisplay_showSequence(uint32_t icon, bool (*shown)(void), bool (*refused)(void),
                                  void (*read)(struct FM_StockDisplaySequence *out));

#endif
