#include "fm_event.h"
#include "x70mod.h"
#include "x70_screen_overlay.h"
#include "ui/render/ov48b_state.h"
#include "../../include/fm_stock_display_status.h"

#ifdef XPP_RAW_VIEW_MOVIE_DRIVE
#include "x70_menu.h"
extern const volatile unsigned char movie_drive;
#else
extern const volatile unsigned char ui_mode[], ui_menu_open[];
#endif
void overlay_draw_canvas_packet(void *packet);

/* Set on the UI task, read on stock's display task. */
X70_SHARED static volatile uint32_t icon;
unsigned int FM_StockDisplay_statusIconStatus;
volatile unsigned int FM_StockDisplay_statusIconDraws;

void FM_StockDisplay_setStatusIcon(uint32_t resource) { icon = resource; }

static void draw(void)
{
    struct ov48b_layout packet;
    uint32_t resource = icon;
#ifdef XPP_RAW_VIEW_MOVIE_DRIVE
    if (!resource || movie_drive == XPP_RAW_VIEW_MOVIE_DRIVE || !x70_menu_rec_without_active_menu()) return;
#else
    if (*ui_mode != 3 || *ui_menu_open || !resource) return;
#endif
    packet = (struct ov48b_layout) {
        .argument_primary = (int)resource, .kind = 5,
        .x = 52, .y = 432, .width = 36, .height = 36,
        .scale_x = 100, .scale_y = 100, .flags = 0x12, .colors = {100, 0, 0}
    };
    overlay_draw_canvas_packet(&packet);
    ++FM_StockDisplay_statusIconDraws;
}

static void initialize(void)
{
    FM_StockDisplay_statusIconStatus = x70_screen_overlay_register(draw);
}
FM_ON(FM_BootSettings, initialize);
