#include "stock_text.h"
#include "focal_stock_text.h"
#include "xpp_menu_entries.h"
#include <string.h>

extern const unsigned short *resource_data(unsigned int resource, unsigned int line);

int FM_XppFocal_appendStockText(unsigned int resource, unsigned int line,
                                char *out, unsigned int capacity, unsigned int *used)
{
    /* Keep the private-use film logos for the stock font. */
    return Focal_StockText_append(resource_data(resource, line), out,
                                       capacity, used, 0xe100u);
}

int FM_XppFocal_stockText(unsigned int resource, char *out, unsigned int capacity)
{
    unsigned int used = 0;
    if (!out || !capacity) return 0;
    out[0] = 0;
    if (resource && FM_XppFocal_appendStockText(resource, 0, out, capacity, &used) && used)
        return 1;
    out[0] = 0;
    return 0;
}

/* Values may name stock messages or the menu engine's declared UTF-8 captions. */
int FM_XppFocal_valueText(unsigned int resource, char *out, unsigned int capacity)
{
    const char *text;
    unsigned int length = 0;
    if (!out || !capacity) return 0;
    text = xpp_menu_word_text(resource);
    if (!text) return FM_XppFocal_stockText(resource, out, capacity);
    out[0] = 0;
    while (length < capacity && text[length]) ++length;
    if (!length || length == capacity) return 0;
    memcpy(out, text, length + 1u);
    return 1;
}
