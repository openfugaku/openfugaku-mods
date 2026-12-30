/* Read stock icon metadata from resident storage. The equivalent stock getters
 * live in an overlay, so the menu cannot call them in an arbitrary mode. */
#include <stdint.h>
#include "xpp_menu_layout.h"

struct stock_icon_descriptor {
    uint16_t width, height;
    uint8_t kind;
    uint8_t reserved[3];
    uint32_t payload;
};

_Static_assert(sizeof(struct stock_icon_descriptor) == 12, "Stock icon descriptor stride");

static const struct stock_icon_descriptor *descriptor(unsigned int word)
{
    unsigned int index = word - 0xff000000u;
    if (index > XPP_STOCK_ICON_LAST_INDEX) return 0;
    if (index < XPP_STOCK_ICON_SPLIT_INDEX) {
        const struct stock_icon_descriptor *table = (const void *)(uintptr_t)XPP_STOCK_ICON_TABLE;
        return &table[index];
    }
    const struct stock_icon_descriptor *table = (const void *)(uintptr_t)XPP_STOCK_ICON_FINAL_TABLE;
    return &table[index - XPP_STOCK_ICON_SPLIT_INDEX];
}

unsigned int icon_kind(unsigned int word)
{
    const struct stock_icon_descriptor *icon = descriptor(word);
    return icon ? icon->kind : 0;
}

unsigned int icon_width(unsigned int word)
{
    const struct stock_icon_descriptor *icon = descriptor(word);
    return icon ? icon->width : 0;
}

unsigned int icon_height(unsigned int word)
{
    const struct stock_icon_descriptor *icon = descriptor(word);
    return icon ? icon->height : 0;
}
