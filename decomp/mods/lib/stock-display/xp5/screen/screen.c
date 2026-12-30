#include "../../include/fm_stock_display_screen.h"
#include "fm_stock_display_xp5_chain.h"
#include "fm_stock_display_xp5_item.h"

void FM_StockDisplay_screenBox(int left, int top, int width, int height, uint32_t rgba)
{
    struct FM_StockDisplayXp5Item item;
    struct FM_StockDisplayXp5Color color;
    if (left < 0) {
        width += left;
        left = 0;
    }
    if (top < 0) {
        height += top;
        top = 0;
    }
    if (width > 0xffff) width = 0xffff;
    if (height > 0xffff) height = 0xffff;
    color.alpha = (uint8_t)(((rgba >> 24) * 100u + 127u) / 255u);
    if (width <= 0 || height <= 0 || left > 0xffff || top > 0xffff || !color.alpha)
        return;
    color.red = (uint8_t)rgba;
    color.green = (uint8_t)(rgba >> 8);
    color.blue = (uint8_t)(rgba >> 16);
    FM_StockDisplayXp5_box(&item, (uint16_t)left, (uint16_t)top, (uint16_t)width,
                           (uint16_t)height, color);
    FM_StockDisplay_draw(&item);
}
