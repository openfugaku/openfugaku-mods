#include "rec_display.h"

#include "StockDisplay.h"
#include "fm_focal_host.h"
#include "fm_osd_capture.h"
#include "fm_stock_display.h"

#ifndef FM_FOCALIZED_UI_NATIVE_REC
#define FM_FOCALIZED_UI_NATIVE_REC 0
#endif

/* The bridge waits for stock's first frame at most this long after its
 * first native display; a stock frame that never becomes drawable leaves
 * stock's own display, as before. */
#define BRIDGE_LIMIT_MS 3000u
/* A boot that does not reach the shooting display this long after the
 * first step (a playback start) ends the bridge unused. */
#define WAIT_LIMIT_MS 5000u

/* How soon a waiting bridge looks at stock's screen and settings again, and
 * how soon a showing one reads its live values (exposure, clock) again. */
#define RECHECK_MS 10u
#define REFRESH_MS 30u

enum bridge { BRIDGE_WAITING, BRIDGE_SHOWING, BRIDGE_DONE };

/* Written on the UI task only. */
static volatile int bridge = FM_FOCALIZED_UI_NATIVE_REC ? BRIDGE_WAITING : BRIDGE_DONE;
static unsigned int bridge_started_ms, waiting_since_ms;
static int waiting_timed;

/* The items the bridge shows, and the ones its next decision collects. */
#define NATIVE_ITEMS 96u

#if FM_FOCALIZED_UI_NATIVE_REC
struct native_frame {
    unsigned int count, revision;
    /* A packet the body could not translate, or more than fit. */
    int failed;
    struct FM_OSDItem items[NATIVE_ITEMS];
};
static struct native_frame frames[2];
static unsigned int shown_frame;
#endif

/* A body without a part draws nothing natively. */
__attribute__((weak)) int Focalized_recDraw(void)
{
    return 0;
}

__attribute__((weak)) int Focalized_recItem(const void *packet, struct FM_OSDItem *item)
{
    (void)packet;
    (void)item;
    return -1;
}

static void end_bridge(void)
{
    if (bridge == BRIDGE_DONE) return;
    bridge = BRIDGE_DONE;
    FM_FocalHost_changed();
}

#if FM_FOCALIZED_UI_NATIVE_REC
static struct native_frame *collecting;

/* FNV-1a over the bytes that are drawn. */
static unsigned int mix(unsigned int hash, const void *bytes, unsigned int length)
{
    const unsigned char *byte = (const unsigned char *)bytes;
    while (length--) hash = (hash ^ *byte++) * 16777619u;
    return hash;
}

static void collected(void *self, const void *packet)
{
    struct native_frame *frame = self;
    struct FM_OSDItem item;
    int drawn;
    if (frame->failed) return;
    drawn = Focalized_recItem(packet, &item);
    if (drawn < 0 || (drawn && frame->count == NATIVE_ITEMS)) {
        frame->failed = 1;
        return;
    }
    if (drawn) frame->items[frame->count++] = item;
}
#endif

void Focalized_recPacket(void *packet)
{
#if FM_FOCALIZED_UI_NATIVE_REC
    if (!collecting || collecting->failed) return;
    if (!FM_StockDisplay_collect(packet, collected, collecting)) collecting->failed = 1;
#else
    (void)packet;
#endif
}

/* 1 when the body drew the complete display. Kept out of line: the boot
 * measurement times it as the bridge's cost per decision. */
__attribute__((noinline)) int Focalized_recDisplayCollect(void)
{
#if FM_FOCALIZED_UI_NATIVE_REC
    struct native_frame *next = &frames[shown_frame ^ 1u];
    unsigned int index, hash = 2166136261u;

    next->count = 0;
    next->failed = 0;
    collecting = next;
    index = (unsigned int)Focalized_recDraw();
    collecting = 0;
    if (!index || next->failed || !next->count) return 0;
    for (index = 0; index < next->count; ++index) {
        /* Field by field: an item has no padding (osd-capture checks). */
        hash = mix(hash, &next->items[index], sizeof next->items[index]);
    }
    next->revision = hash ? hash : 1u;
    if (next->revision != frames[shown_frame].revision ||
        next->count != frames[shown_frame].count) {
        shown_frame ^= 1u;
        FM_FocalHost_changed();
    }
    return 1;
#else
    return 0;
#endif
}

static int decide(void)
{
    return Focalized_recDisplayCollect();
}

void Focalized_recDisplayStep(void)
{
    if (bridge == BRIDGE_DONE) return;
    /* Stock's frame carries every indicator: the layer draws it from now
     * on, in the same show. */
    if (Focalized_stockDisplayShown() || FM_FocalHost_failed()) {
        end_bridge();
        return;
    }
    if (bridge == BRIDGE_SHOWING &&
        FM_FocalHost_timestampMs() - bridge_started_ms >= BRIDGE_LIMIT_MS) {
        end_bridge();
        return;
    }
    if (!decide()) {
        if (bridge == BRIDGE_SHOWING) {
            /* Stock left its shooting display, or the display is one the
             * body cannot draw whole: stock's own takes over. */
            end_bridge();
            return;
        }
        if (!waiting_timed) {
            waiting_timed = 1;
            waiting_since_ms = FM_FocalHost_timestampMs();
        } else if (FM_FocalHost_timestampMs() - waiting_since_ms >= WAIT_LIMIT_MS) {
            end_bridge();
            return;
        }
        /* Booting: look again shortly without holding the UI task. The
         * first stock frame or another screen ends the bridge. */
        if (FM_FocalHost_wakeAfter(RECHECK_MS) < 0) {}
        return;
    }
    if (bridge == BRIDGE_WAITING) {
        bridge = BRIDGE_SHOWING;
        bridge_started_ms = FM_FocalHost_timestampMs();
        FM_FocalHost_changed();
    }
    /* Live values (exposure, the clock) change without an event; stock's
     * first frame ends the bridge through the capture's changed callback. */
    if (FM_FocalHost_wakeAfter(REFRESH_MS) < 0) {}
}

int Focalized_recDisplayShown(void)
{
    return bridge == BRIDGE_SHOWING;
}

unsigned int Focalized_recDisplayCount(unsigned int *revision)
{
#if FM_FOCALIZED_UI_NATIVE_REC
    if (bridge != BRIDGE_SHOWING) return 0;
    *revision = frames[shown_frame].revision;
    return frames[shown_frame].count;
#else
    (void)revision;
    return 0;
#endif
}

void Focalized_recDisplayItem(unsigned int index, struct FM_OSDItem *item)
{
#if FM_FOCALIZED_UI_NATIVE_REC
    *item = frames[shown_frame].items[index];
#else
    (void)index;
    *item = (struct FM_OSDItem){0};
#endif
}
