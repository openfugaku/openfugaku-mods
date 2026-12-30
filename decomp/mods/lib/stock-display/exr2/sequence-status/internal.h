#ifndef FM_SEQUENCE_STATUS_INTERNAL_H
#define FM_SEQUENCE_STATUS_INTERNAL_H

#include "../../include/fm_stock_display_sequence.h"

/* The sequence is selected, whatever the display shows. */
bool FM_StockDisplay_sequenceShown(void);
/* It is, and the shooting display is up with no menu over it. */
bool FM_StockDisplay_sequenceVisible(void);
bool FM_StockDisplay_sequenceRefused(void);

#endif
