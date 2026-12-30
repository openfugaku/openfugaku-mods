/* BATTERYON uses the direct sprite path instead of a draw-object packet.
 * Change only the measured standard-LCD battery call; leave slot choice,
 * resource, palette, visibility and blinking decisions to stock.
 * lib/stock-display/xpp/corners/evidence.md has the evidence. */
#include "x70mod.h"
#include "fm_hook.h"
#include "fm_stock_display_xpp_corners.h"

struct sprite {
    unsigned int screen, x, y, width, height, to_x, to_y, first, last, other;
};
static const struct sprite battery = { XPP_STOCK_DISPLAY_CORNER_BATTERY_SPRITE };

extern volatile unsigned short osd_current_screen;
X70_SHARED unsigned int FM_StockDisplay_cornerSpriteMoves;

int FM_StockDisplay_cornerBatterySprite(unsigned int *args)
{
    const unsigned int resource = args[4];
    if (args[0] == battery.x && args[1] == battery.y && args[2] == battery.width && args[3] == battery.height &&
        ((resource >= battery.first && resource <= battery.last) || resource == battery.other) &&
        osd_current_screen == battery.screen && FM_StockDisplayXpp_cornersMoved()) {
        args[0] = battery.to_x;
        args[1] = battery.to_y;
        ++FM_StockDisplay_cornerSpriteMoves;
    }
    return 0;
}
FM_HOOK_ENTRY_ARGS(icon_draw_e, FM_StockDisplay_cornerBatterySprite);
