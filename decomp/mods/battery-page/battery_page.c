/* Stock's BATTERY AGE page with capacity at full, battery health and time left.
 * Stock reads the batteries and opens, draws and closes the page; this adds
 * what the page shows. */
#include "fm_battery_page.h"
#include "fm_power.h"
#include "fm_stock_screens.h"

static struct FM_BatteryPageState state;

static int readInput(struct FM_BatteryPageInput *input, int layoutWidth)
{
    static const enum FM_PowerSlot order[3] = {
        FM_POWER_SLOT_BODY, FM_POWER_SLOT_GRIP_LEFT, FM_POWER_SLOT_GRIP_RIGHT,
    };
    struct FM_PowerBatteries batteries;
    if (FM_Power_batteries(&batteries) != 0)
        return 0;
    for (int i = 0; i < 3; ++i) {
        const struct FM_PowerBattery *battery = &batteries.slot[order[i]];
        input->pack[i] = (struct FM_BatteryPack){
            .percent = battery->percent,
            .full_mah = battery->fullMah,
            .remaining_mah = battery->remainingMah,
            .health = battery->healthPercent,
            .present = battery->present,
        };
    }
    input->usb_power = batteries.usbPower;
    input->ticks_10ms = batteries.ticks10ms;
    input->layout_w = (uint16_t)layoutWidth;
    return 1;
}

/* On stock's battery task, with the page open or closed. The library keeps one
 * value per 14 s or more and compares the others with it. */
static void sample(void)
{
    struct FM_BatteryPageInput input;
    if (readInput(&input, 0))
        FM_BatteryPage_sample(&state, &input);
}
FM_ON(FM_BatteryRefreshed, sample);

/* The page is laid out for 720 units across. Display task only. */
static int layoutWidth = 720;

static int scaled(int x)
{
    return x * layoutWidth / 720;
}

static void text(int x, int y, const char *string, unsigned size, uint32_t rgb)
{
    FM_StockScreens_text(scaled(x), y, string, scaled((int)size), (int)size, rgb);
}

static void box(int x, int y, int w, int h, uint32_t rgb)
{
    FM_StockScreens_box(scaled(x), y, scaled(x + w) - scaled(x), h, rgb);
}

static void draw(const struct FM_StockScreenDrawn *drawn)
{
    static const struct FM_BatteryPageCanvas canvas = {text, box};
    struct FM_BatteryPageInput input;
    if (drawn->screen != FM_STOCK_SCREEN_BATTERY_AGE || !readInput(&input, drawn->width))
        return;
    layoutWidth = drawn->width;
    FM_BatteryPage_draw(&state, &input, &canvas);
}
FM_ON(FM_StockScreenDrawn, draw);
