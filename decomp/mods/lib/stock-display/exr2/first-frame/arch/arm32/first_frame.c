/* Stock's focus frame is a rectangle overlay, not an OSD item: it is withheld
 * with the items, so no frame shows it alone. */
#include "api.h"
#include "x70mod.h"
#include "fm_log.h"
#include "fm_startup.h"
#include "x70_compositor.h"
#include "../../../../include/fm_stock_display.h"
#include "../../../../include/fm_stock_display_first_frame.h"

/* A release that has not come by then lets stock draw with the defaults:
 * the limit counts from the first withheld item. */
#define LIMIT_MS 2000u
#define OVERLAY_REDRAW 2

/* 0 drawing, 1 armed, 2 withholding since started. */
static X70_SHARED volatile int state;
static X70_SHARED int started;

bool FM_StockDisplay_firstFrameHolds(void) { return true; }

void FM_StockDisplay_firstFrameHold(void)
{
    /* The settings read starts in Background. */
    FM_Startup_firstFrameNeedsBackground();
    state = 1;
}

void FM_StockDisplay_firstFrameRelease(void)
{
    if (!__sync_lock_test_and_set(&state, 0)) return;
    x70_compositor_withhold_stock_marks(X70_STOCK_MARKS_HUD, 0);
    playback_post_event_41e9(OVERLAY_REDRAW);
}

static int withheld(void)
{
    int ticks;
    if (__sync_bool_compare_and_swap(&state, 1, 2)) {
        dispatch_get_ticks(&ticks);
        started = ticks;
        x70_compositor_withhold_stock_marks(X70_STOCK_MARKS_HUD, 1);
    }
    if (state == 2 && dispatch_elapsed_milliseconds(started) >= (int)LIMIT_MS &&
        __sync_bool_compare_and_swap(&state, 2, 0)) {
        /* Stock keeps drawing, so its items pass from here on. */
        FM_LOG_TEXT("stock-display first frame: not released in time", LIMIT_MS);
        x70_compositor_withhold_stock_marks(X70_STOCK_MARKS_HUD, 0);
    }
    return state != 0;
}

/* A collecting run (a display drawn before stock's own) is held while stock's
 * is, but only stock's draws start the hold and its limit. */
static void first_frame(void *data, const struct FM_StockDisplayChain *next)
{
    if (FM_StockDisplay_collecting(next) ? state != 0 : withheld()) return;
    FM_StockDisplay_next(data, next);
}
FM_STOCK_DISPLAY_FILTER(10, first_frame);
