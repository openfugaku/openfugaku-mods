#ifndef FM_STOCK_ASPECT_SAVED_H
#define FM_STOCK_ASPECT_SAVED_H

#include <stdint.h>

/*
 * A copy of stock's settings on its way to flash: replace the aspect codes
 * stock does not offer, 65:24 and 7:6, with 3:2 at the given offsets.
 */
void FM_StockAspectSaved_filter(uint8_t *record, const unsigned int *offsets,
                                unsigned int count);

#endif
