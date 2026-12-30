/* The X-T4 2.12 touch panel wake the Focal host needs while one of its pages captures touch.
 *
 * Stock X-T4 2.12 UI (0x01fa9880) suspends and disables the touchPanel task (0x01215d60)
 * in REC mode whenever TOUCH FUNCTION or TOUCH SCREEN MODE is off, and only re-enables it
 * when stock opens its own MENU/Q screen. Because focalized-ui intercepts MENU/OK and Q in
 * REC, wake the stock touch driver while a Focal page captures touch and restore on close. */
#include "../../include/target/fm_focal_host_panel.h"
#include "gen/focal_host_xp4_panel_wake_target.generated.h"
#include <stdint.h>

/* Stock's touch panel driver: enable (int), suspend (int), and its state record
 * (enabled at +3, suspended at +4). */
static void panel_enable(int on)
{
    ((void (*)(int))(uintptr_t)FOCAL_HOST_XP4_PANEL_WAKE_TOUCH_PANEL_ENABLE)(on);
}
static void panel_suspend(int on)
{
    ((void (*)(int))(uintptr_t)FOCAL_HOST_XP4_PANEL_WAKE_TOUCH_PANEL_SUSPEND)(on);
}
static volatile unsigned char *panel_state(void)
{
    return (volatile unsigned char *)(uintptr_t)FOCAL_HOST_XP4_PANEL_WAKE_TOUCH_PANEL_STATE;
}
static unsigned char saved_valid;
static unsigned char saved_enable;
static unsigned char saved_suspend;

void FM_FocalHostPanel_opened(void)
{
    unsigned char enabled = panel_state()[3];
    unsigned char suspended = panel_state()[4];
    if (!saved_valid) {
        saved_enable = enabled;
        saved_suspend = suspended;
        saved_valid = 1;
    }
    if (suspended) panel_suspend(0);
    if (!enabled) panel_enable(1);
}

void FM_FocalHostPanel_closed(void)
{
    if (!saved_valid) return;
    saved_valid = 0;
    if (!saved_enable) panel_enable(0);
    if (saved_suspend) panel_suspend(1);
}

/* The X-T4's screen folds round, and its panel then reports positions turned by 180 degrees (or mirrored, facing
 * forwards) against the picture. Stock's UI turns every touch event by the fold switches before its own hit test: the
 * event's words 1 and 2 are x and y in the 900x600 panel. Q's tiles answered at the opposite corner without this on
 * the camera (RAW gave SHADOW, FILM gave HIGHLIGHT). The routine reads settings and the switches only; it runs here on
 * the UI task, as in stock. */
void FM_FocalHostPanel_unfold(unsigned short *x, unsigned short *y)
{
    enum { WIDTH = 900, HEIGHT = 600 };
    int event[11] = {0};
    if (*x >= WIDTH) *x = WIDTH - 1;
    if (*y >= HEIGHT) *y = HEIGHT - 1;
    event[1] = *x;
    event[2] = *y;
    ((void (*)(int *))(uintptr_t)FOCAL_HOST_XP4_PANEL_WAKE_TOUCH_EVENT_TURN)(event);
    if (event[1] >= 0 && event[1] < WIDTH) *x = (unsigned short)event[1];
    if (event[2] >= 0 && event[2] < HEIGHT) *y = (unsigned short)event[2];
}
