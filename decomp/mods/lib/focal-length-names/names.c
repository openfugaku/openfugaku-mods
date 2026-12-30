#include "fm_focal_length_names.h"
#include "fm_stock_focal_length.h"

#if FM_STOCK_FOCAL_LENGTH_FORGOTTEN
void FM_FocalLengthNames_set(const struct FM_StockFocalLengthNames *names) { FM_StockFocalLengthNames_set(names); }
void FM_FocalLengthNames_refresh(void) { FM_StockFocalLengthNames_refresh(); }
#endif
