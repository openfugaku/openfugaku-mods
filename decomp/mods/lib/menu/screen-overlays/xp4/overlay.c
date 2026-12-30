/* lib/menu/screen-overlays on the X-Processor 4 (X-T3 5.11): passive screen overlays and the foreground
 * painter (contract: lib/menu/include/x70_screen_overlay.h; registry: ../registry.c).
 *
 * The X-T3 has no OSD object pool and no aux-text pass. vglib copies its VG surface into the A,B,G,R
 * pixmap of a display and then calls osd_present_display to hand that pixmap to its LCD
 * controller. Its entry is hooked here: the registered painters run once per present of the rear
 * screen (display 0, X-T3 720x480) and of the viewfinder (display 1, 1280x960) with the pixmap as the
 * current frame of lib/osd-image, so every painter blends its pixels over the stock ones, and the
 * stock function then presents the result. Painters size their drawing from the current frame.
 * While a menu is open, the viewfinder shows the rear screen's 720x480 menu layout stretched to its
 * frame (emulated X-T3 5.11: BACK EXIT at x 523..650, rows 449..474 on the rear screen and at x
 * 928..1155, rows 898..949 in the viewfinder). The viewfinder frame is then given that layout, so a
 * painter that places itself against the stock menu lands at the same place on both displays
 * (camera run ar-full-7: the BUILD OVERLAY menu footer drawn at rear screen coordinates floated in
 * the middle of the viewfinder). Live view in the viewfinder has its own layout and stays at frame
 * coordinates. Stock recopies the whole surface on every frame, so painters draw on every call.
 * Other displays (HDMI) pass through untouched. Stock shooting information is not hidden while the foreground
 * painter is visible. x70_screen_overlay_post is not provided. */
#include <stdint.h>
#include "x70_osd_frame.h"
#include "x70_screen_overlay.h"
#include "fm_hook.h"
#include "../registry.h"

/* Stock display indices and pixmap sizes: the rear screen and the viewfinder (x70_osd_frame.h; the
 * X-Pro3 2.00's rear screen is 900 x 600, its rows 912 pixels apart: emulated presents, 2026-12-03). */
#define LCD_DISPLAY 0
#define LCD_WIDTH XPP_OVERLAY_LCD_WIDTH
#define LCD_HEIGHT XPP_OVERLAY_LCD_HEIGHT
#define EVF_DISPLAY 1
#define EVF_WIDTH XPP_OVERLAY_EVF_WIDTH
#define EVF_HEIGHT XPP_OVERLAY_EVF_HEIGHT

/* Stock: set while a menu, chooser or popup is open. */
extern volatile unsigned char menu_open;

/* 1 on a body whose passes run from its LCD controller hooks instead (X-T4 2.12:
 * xt4-212/frame_tick.c defines it, README.md). A pass here would draw with lib/osd-image's one
 * frame state outside those passes' lock, and could cut a pass in progress short. */
__attribute__((weak)) volatile const unsigned char x70_screen_overlay_frame_hooks = 0;
/* Diagnostics: presents passed through because of that. */
volatile unsigned int screen_overlay_present_skips;

/* The painters' pass for one present: display, its size and the pixel buffer the LCD controller scans next. */
int screen_overlay_present(unsigned int display, const unsigned short *size, void *pixels)
{
    int enable = 0;
    if (x70_screen_overlay_frame_hooks) {
        screen_overlay_present_skips++;
        return 0;
    }
    if (size && pixels && ((display == LCD_DISPLAY && size[0] == LCD_WIDTH && size[1] == LCD_HEIGHT) ||
                           (display == EVF_DISPLAY && size[0] == EVF_WIDTH && size[1] == EVF_HEIGHT))) {
        x70_osd_frame_begin(pixels, size[0], size[1], display);
        x70_osd_frame_stride(XPP_OVERLAY_ROW_PIXELS(size[0]));
        if (display == EVF_DISPLAY && menu_open) x70_osd_frame_layout(LCD_WIDTH, LCD_HEIGHT);
        x70_screen_overlay_run();
#ifdef XPP_OVERLAY_PRESENT_ENABLE
        /* X-T30 II 2.04: 01257b30 decides whether to show the OSD before
         * our painters run. An idle playback scene has no stock objects. */
        int top, bottom;
        x70_osd_frame_dirty_rows(&top, &bottom);
        enable = top < bottom;
#endif
        x70_osd_frame_end();
    }
    return enable;
}

/* osd_present_display(display, const struct { u16 width, height; } *size, pixels, flag, ...) */
int screen_overlay_present_hook(unsigned int *args)
{
    /* Only a qualified target can request this override. 01257ff0 passes
     * its fifth argument to 0122b578 (OSD enable), not the picture layer. */
    if (screen_overlay_present(args[0], (const unsigned short *)(uintptr_t)args[1],
                               (void *)(uintptr_t)args[2]))
        args[4] = 1;
    return 0;
}
FM_HOOK_ENTRY_ARGS(osd_present_display, screen_overlay_present_hook);

/* x70_screen_overlay_register_full_frame (x70_screen_overlay.h): painters already draw into the whole surface here;
 * the X-T4 body (xt4-212/frame_tick.c) overrides this. */
__attribute__((weak)) int x70_screen_overlay_register_full_frame(int (*wanted)(void))
{
    return wanted ? 0 : -22;
}

/* No live-view label here; the X-T4 body overrides this too. */
__attribute__((weak)) void FM_ScreenOverlay_opaqueLabel(void)
{
}
