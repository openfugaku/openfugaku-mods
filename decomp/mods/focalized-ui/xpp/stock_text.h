#ifndef FM_XPP_FOCAL_STOCK_TEXT_H
#define FM_XPP_FOCAL_STOCK_TEXT_H

int FM_XppFocal_appendStockText(unsigned int resource, unsigned int line,
                               char *out, unsigned int capacity, unsigned int *used);
int FM_XppFocal_stockText(unsigned int resource, char *out, unsigned int capacity);
int FM_XppFocal_valueText(unsigned int resource, char *out, unsigned int capacity);

#endif
