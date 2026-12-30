/* FM_StockDisplay_screenBox sends one box record per visible box, with the
 * color in stock's order and its alpha in hundredths, and cuts a box at the
 * left and top edges. */
#include <stdint.h>
#include <stdio.h>
#include "fm_stock_display_screen.h"
#include "fm_stock_display_xp5_item.h"
#include "stock_display_xp5_items_target.generated.h"

static struct FM_StockDisplayXp5Item sent;
static unsigned draws;

void FM_StockDisplay_draw(void *packet)
{
    sent = *(const struct FM_StockDisplayXp5Item *)packet;
    ++draws;
}

static int expect(const char *name, int condition)
{
    if (!condition)
        printf("%s\n", name);
    return condition;
}

int main(void)
{
    int ok = 1;
    FM_StockDisplay_screenBox(40, 50, 300, 20, 0x80112233u);
    ok &= expect("one record", draws == 1);
    ok &= expect("kind", sent.kind == STOCK_DISPLAY_XP5_ITEMS_STOCK_ITEM_BOX_KIND);
    ok &= expect("place", sent.left == 40 && sent.top == 50);
    ok &= expect("size", sent.width == 300 && sent.height == 20 && sent.clip_width == 300 &&
                             sent.clip_height == 20);
    ok &= expect("color", sent.foreground.red == 0x33 && sent.foreground.green == 0x22 &&
                              sent.foreground.blue == 0x11 && sent.foreground.alpha == 50);

    FM_StockDisplay_screenBox(-4, -6, 10, 10, 0xff0000ffu);
    ok &= expect("cut at the edges", draws == 2 && sent.left == 0 && sent.top == 0 &&
                                         sent.width == 6 && sent.height == 4 &&
                                         sent.foreground.alpha == 100);

    FM_StockDisplay_screenBox(0, 0, 0, 10, 0xff0000ffu);
    FM_StockDisplay_screenBox(-10, 0, 10, 10, 0xff0000ffu);
    FM_StockDisplay_screenBox(0, 0, 10, 10, 0x00ffffffu);
    FM_StockDisplay_screenBox(0, 0, 10, 10, 0x01ffffffu);
    ok &= expect("empty and transparent boxes send nothing", draws == 2);
    return ok ? 0 : 1;
}
