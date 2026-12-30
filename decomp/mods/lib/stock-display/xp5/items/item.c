#include "fm_stock_display_xp5_item.h"
#include "stock_display_xp5_items_target.generated.h"

/* No atlas frame: the low 16 bits select one, and a box with a frame samples it. */
#define NO_FRAME 0xff000000u
static void clear(struct FM_StockDisplayXp5Item *item)
{
    unsigned char *bytes = (unsigned char *)item;
    for (size_t i = 0; i < sizeof *item; ++i)
        bytes[i] = 0;
}

void FM_StockDisplayXp5_box(struct FM_StockDisplayXp5Item *item, uint16_t left, uint16_t top,
                            uint16_t width, uint16_t height, struct FM_StockDisplayXp5Color color)
{
    clear(item);
    item->resource = NO_FRAME;
    item->kind = STOCK_DISPLAY_XP5_ITEMS_STOCK_ITEM_BOX_KIND;
    item->left = left;
    item->top = top;
    item->width = item->clip_width = width;
    item->height = item->clip_height = height;
    item->layer = STOCK_DISPLAY_XP5_ITEMS_STOCK_ITEM_LAYER;
    item->foreground = color;
}

void FM_StockDisplayXp5_text(struct FM_StockDisplayXp5Item *item, enum FM_StockDisplayXp5Font font,
                             const char *text, uint16_t left, uint16_t top, uint16_t cell_width,
                             uint16_t cell_height, struct FM_StockDisplayXp5Color color)
{
    clear(item);
    item->text = text;
    item->kind = font == FM_STOCK_DISPLAY_XP5_FONT_DIGITS ? STOCK_DISPLAY_XP5_ITEMS_STOCK_ITEM_DIGITS_KIND
               : font == FM_STOCK_DISPLAY_XP5_FONT_SMALL_TEXT ? STOCK_DISPLAY_XP5_ITEMS_STOCK_ITEM_SMALL_TEXT_KIND
               : STOCK_DISPLAY_XP5_ITEMS_STOCK_ITEM_TEXT_KIND;
    item->left = left;
    item->top = top;
    item->width = cell_width;
    item->height = cell_height;
    item->layer = STOCK_DISPLAY_XP5_ITEMS_STOCK_ITEM_LAYER;
    item->foreground = color;
}
