/* A mod's status icon on X-Processor 4 (fm_stock_display_status.h), drawn with the screen's own pixels: there is no
 * canvas packet on this processor. The X-T20's place (52,432) holds the X-S10's shooting mode tile, so it stands under
 * the exposure scale at the left edge, which the standard and the INFO display leave empty. The viewfinder's 1024x768
 * layout has the scale elsewhere, and the icon under it too.
 * Stock redraws the shooting display only when its own drawing changes, so a switch asks for one pass. The icon is for
 * stills: it is left out while the live view is in movie mode. */
#include "x70mod.h"
#include "fm_event.h"
#include "x70_osd_image.h"
#include "x70_screen_overlay.h"
#include "../../include/fm_stock_display_status.h"

extern const volatile unsigned char ui_mode, menu_open, live_params_movie_cache;
extern void disp_osd_present_request(void);

enum { UI_REC = 3, VIEWFINDER = 1, LEFT = 4, TOP = 354, VIEWFINDER_LEFT = 19, VIEWFINDER_TOP = 494 };

/* Set on the UI task, read on the display's. */
X70_SHARED static volatile uint32_t icon;
unsigned int FM_StockDisplay_statusIconStatus;
volatile unsigned int FM_StockDisplay_statusIconDraws;

void FM_StockDisplay_setStatusIcon(uint32_t resource)
{
    if (icon == resource) return;
    icon = resource;
    disp_osd_present_request();
}

static void draw(void)
{
    const unsigned char *levels = (const unsigned char *)icon;
    unsigned int row[FM_STATUS_ICON_SIZE], x, y, level, ink;
    const int viewfinder = x70_osd_frame_display() == VIEWFINDER;
    const int left = viewfinder ? VIEWFINDER_LEFT : LEFT, top = viewfinder ? VIEWFINDER_TOP : TOP;

    if (ui_mode != UI_REC || menu_open || live_params_movie_cache == 1 || !levels) return;
    for (y = 0; y < FM_STATUS_ICON_SIZE; ++y) {
        for (x = 0; x < FM_STATUS_ICON_SIZE; ++x) {
            level = levels[(y * FM_STATUS_ICON_SIZE + x) / 2] >> (x & 1 ? 4 : 0) & 15;
            ink = (level - 8) * 255 / 7;
            row[x] = level < 8 ? level * 255 / 7 : 0xffu | ink << 8 | ink << 16 | ink << 24;
        }
        FM_Osd_drawBitmap(left, top + (int)y, row, FM_STATUS_ICON_SIZE, 1);
    }
    ++FM_StockDisplay_statusIconDraws;
}

static void initialize(void) { FM_StockDisplay_statusIconStatus = (unsigned int)x70_screen_overlay_register(draw); }
FM_ON(FM_BootSettings, initialize);
