/* The single XPP entry hook on lv_display_prepare. See ../README.md. */
#ifndef XPP_LIVE_VIEW_HANDOFF_H
#define XPP_LIVE_VIEW_HANDOFF_H

#include <stdint.h>

#include "fm_event.h"

struct FM_XppLiveViewFrame {
    uintptr_t address;
    unsigned int kind, extent, stride, horizontal, vertical;
    unsigned int width, height;
    int target_x, target_y;
    unsigned char reverse_x, reverse_y, enabled, flag_2b;
    unsigned short offset;
};

/* Where the visible picture lies in a slot, in pixels (two bytes each). Rows top..bottom and columns left..right,
 * the ends not included; left and right are even, so they fall on whole YCbCr words. */
struct FM_XppLiveViewPicture {
    unsigned int slot_width, slot_rows;
    unsigned int top, bottom, left, right;
};

/* Reads a frame descriptor: 1 and *picture for a slot of the LCD (720 wide) or the EVF (1024 wide), 0 for any other.
 * The descriptor's `horizontal` halfwords are the rows the display hides at the top and bottom, `vertical` the
 * columns at the left and right (stock tables 0x1b034b4 LCD / 0x1b037a8 EVF on the X-T20): 37/38 rows on the LCD and
 * 53/53 on the EVF for 16:9 (movie mode and 16:9 stills), 120/120 columns for 1:1. A slot is taken when it fills the
 * window (then the crop hides part of it) or is exactly the visible part. Interrupt context; touches no frame. */
int FM_XppLiveView_picture(const struct FM_XppLiveViewFrame *frame, struct FM_XppLiveViewPicture *picture);

enum FM_XppLiveViewPaint {
    FM_XppLiveViewPaint_STOCK,
    FM_XppLiveViewPaint_SKIP,
    FM_XppLiveViewPaint_UNCACHED,
    /* A mod-owned cached plane outside the graphics pool: the painter must
     * clean the lines the display reads. */
    FM_XppLiveViewPaint_CACHED,
};

struct FM_XppLiveViewPaintRoute {
    unsigned int complete;
    enum FM_XppLiveViewPaint target;
};

/* Roles execute synchronously for the verified caller, in interrupt context.
 * args[-1] is the return address, args[0] the display unit, and args[1] the
 * frame descriptor. Stock runs with args[0..3] after the roles finish. */
int xpp_live_view_present(unsigned int *args);

/* Observer: may only read the frame the descriptor addresses after the
 * presenter (and its substitution) and before the stream and the painter.
 * `presented` is the presenter's answer for this frame. An observer must
 * not write the frame, allocate, lock, perform card I/O or use NEON/VFP
 * registers: it runs in interrupt context, typically doing nothing unless
 * a reader has asked for this frame. */
struct FM_XppLiveViewObserved {
    unsigned int *args;
    int presented;
};
FM_EVENT(FM_XppLiveViewObserved, FM_EVENT_TASK,
         "lv_display_prepare, interrupt context: no blocking, no scheduling, no NEON", 0, 0);

/* stock_address is saved before the presenter can change it. With presented
 * set, the stream may only drain its previous route. */
struct FM_XppLiveViewStream {
    unsigned int *args;
    uintptr_t stock_address;
    int presented;
    struct FM_XppLiveViewPaintRoute *paint;
};
FM_EVENT(FM_XppLiveViewStream, FM_EVENT_TASK,
         "lv_display_prepare, interrupt context: no blocking, no scheduling, no NEON", 0, 0);

void xpp_live_view_paint(unsigned int *args, int presented,
                         const struct FM_XppLiveViewPaintRoute *paint);

/* Snapshot DUAL monochrome before the stream worker writes its packed plane. */
struct FM_XppLiveViewGrayAsked {
    int *gray;
};
FM_EVENT(FM_XppLiveViewGrayAsked, FM_EVENT_TASK,
         "lv_display_prepare, interrupt context: no blocking, no scheduling, no NEON", 0, 0);
int FM_XppLiveView_streamGray(void);

#endif
