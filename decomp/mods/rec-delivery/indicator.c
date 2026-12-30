#include "indicator.h"
#include "fm_lifetime_drain.h"
#include "fm_work.h"
#include "x70_menu.h"
#include "x70_osd_image.h"
#include "x70_screen_overlay.h"

#include "badge.h"

/* Below the film simulation and clear of the capture recorder. */
#define LEFT 9
#define TOP 53
/* The stock image compositor may reuse an object with the same source
 * address. Alternate surfaces on a change, never mutate the current one. */
X70_SHARED static unsigned bitmap[2][FM_REC_BADGE_HEIGHT * FM_REC_BADGE_WIDTH];
static unsigned width;
static unsigned front;
static unsigned drawing;

/* One aligned publication for the worker and the passive UILIB painter.
 * From low byte up: phase, eighths, queue depth including this file. */
X70_SHARED static volatile unsigned status;
X70_SHARED static volatile int installed;

/* The badge already is a finished bitmap. Submit it with the stock
 * objects on each pass. Only the UI task writes or presents its pixels. */
static void draw(void)
{
    unsigned view = status;
    __sync_synchronize();
    if (!installed || !view || !x70_menu_rec_without_active_menu()) return;
    if (drawing != view) {
        front ^= 1;
        width = FM_RecBadge_render(bitmap[front], view & 255u, view >> 16, (view >> 8) & 255u);
        drawing = view;
    }
    unsigned height = (view & 255u) >= FM_REC_NO_WIFI ? FM_REC_WARNING_HEIGHT : FM_REC_BADGE_HEIGHT;
    FM_Osd_drawBitmap(LEFT, TOP, bitmap[front], width, height);
}

static void request(void);
FM_WORK_DEFINE(refresh, request, FM_PHASE_OVERLAYS);

static void request(void)
{
    /* A passive redraw can be refused during capture. The painter checks
     * visibility on the UI task and observes only the latest value. */
    if (installed && x70_menu_post(x70_menu_redraw))
        (void)FM_Work_scheduleAfter(&refresh, 100);
}

void FM_RecIndicator_update(enum FM_RecIndicatorPhase phase, unsigned queued,
                            unsigned sent, unsigned total)
{
    unsigned view = 0;
    if (!installed) return;
    if (queued && phase >= FM_REC_CONTACTING && phase <= FM_REC_PAIR_AGAIN) {
        if (queued > 64) queued = 64;
        view = phase | (queued << 16);
        if (phase == FM_REC_SENDING && total) {
            /* Eight steps per file. Rounded-up thresholds avoid overflow
             * and reserve the full bar for the last successful write. */
            unsigned step = 8;
            while (step && sent < (total >> 3) * step + (((total & 7u) * step + 7u) >> 3))
                --step;
            view |= step << 8;
        }
    }
    if (view == status) return;
    __sync_synchronize();
    status = view;
    (void)FM_Work_schedule(&refresh);
}

static int stop(void *context)
{
    (void)context;
    installed = 0;
    status = 0;
    FM_Work_cancel(&refresh);
    return 0;
}

/* The passive registry and its per-pass object pool belong to lib/menu.
 * Leave the recorder's single diagnostic compositor tile untouched. */
static void install(void)
{
    static struct x70_lifetime_drain owner = {0, stop, 0};
    if (FM_Work_prepare() && !x70_lifetime_drain_register(&owner)) {
        installed = !x70_screen_overlay_register(draw);
    }
}
FM_ON(FM_BootScreenOn, install);
