#ifndef FM_FOCAL_LENGTH_NAMES_H
#define FM_FOCAL_LENGTH_NAMES_H

#include "fm_stock_focal_length_names.h"

/* While the camera starts. Only where stock forgets the step (FM_STOCK_FOCAL_LENGTH_FORGOTTEN). */
void FM_FocalLengthNames_set(const struct FM_StockFocalLengthNames *names);
/* The names' `shown` changed its answer. */
void FM_FocalLengthNames_refresh(void);

#endif
