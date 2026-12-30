/* lib/xpp-osd-publish on the X-T4 2.12: keep Focal's frame buffers and stock's pictures apart.
 *
 * Stock places its picture memory by "layout", a number it stores at 0x0372d4e0 (0x02198fc0) and
 * reads for every pool lookup (0x0219965c). The window lies
 * - in layout 0 (stills) and 1 on one slot of each overlapping pool (0x2b, 0x52, 0x53). Both
 *   allocators (0x0219afcc, 0x0219b208) and the free-slot count (0x0219ae04) ask
 *   0x0219a4ac(row) whether a slot is free; the hooks on its three callers answer "in use" for a
 *   row that touches the window. Stock then never hands it out, and its free counts are right.
 *   No busy record is made, so nothing has to be given back at a mode change;
 * - in layout 5 (movie) outside every pool and every movie memory map;
 * - in layout 2 (panorama) inside one 62 MB buffer, and in the others unproven: there the window is
 *   stock's, Focal neither paints nor scans it, and the menu keys go to stock.
 * A switch to such a layout waits for a paint in flight before stock can use the memory. */
#include <stdint.h>
#include "fm_hook.h"
#include "xp4_internal.h"
#include "frame_window_xt4_212.h"
#include "xpp_osd_layout.h"

#ifndef XT4_STOCK_LAYOUT /* the host check substitutes these */
#define XT4_STOCK_LAYOUT (*(const volatile unsigned char *)0x0372d4e0u)
#define XT4_STOCK_SLOT_FREE ((int (*)(const void *, unsigned int))0x0219a4acu)
#define XT4_STOCK_SET_LAYOUT ((void (*)(unsigned int))0x02198fc0u)
extern unsigned int _tx_thread_sleep(unsigned long ticks);
#endif

enum { XT4_LAYOUT_STILLS = 0, XT4_LAYOUT_STILLS_1 = 1, XT4_LAYOUT_MOVIE = 5 };
/* A full repaint takes under 30 ms; the switch waits at most this many 10 ms ticks for one. */
#define XT4_PAINT_WAIT_TICKS 10u

/* A stock pool row (0x1c bytes). A row with a pitch and a height spans pitch * height bytes
 * instead of `bytes`, as 0x0219a4ac itself computes it. */
struct xt4_pool_row {
    unsigned char bank, reserved[3];
    uint32_t address, bytes, pitch, width, height, kind;
};
_Static_assert(sizeof(struct xt4_pool_row) == 0x1c, "stock pool row");

static volatile unsigned int xt4_window_leaving;
static unsigned int xt4_window_given;

FM_EVENT_DEFINE(FM_XppOSDLayoutChanging)

static int xt4_layout_ours(unsigned int layout)
{
    return layout == XT4_LAYOUT_STILLS || layout == XT4_LAYOUT_STILLS_1 || layout == XT4_LAYOUT_MOVIE;
}

int xpp_osd_publish_xt4_window_ours(void)
{
    return !__atomic_load_n(&xt4_window_leaving, __ATOMIC_ACQUIRE) && xt4_layout_ours(XT4_STOCK_LAYOUT);
}

unsigned int xpp_osd_publish_xt4_window_given(void)
{
    return __atomic_load_n(&xt4_window_given, __ATOMIC_ACQUIRE);
}

/* In place of 0x0219a4ac at its three calls: 1 when the row's memory is free. */
int xpp_osd_publish_xt4_slot_free(const struct xt4_pool_row *row, unsigned int argument)
{
    if (row->bank == 0 && xt4_layout_ours(XT4_STOCK_LAYOUT)) {
        uint32_t bytes = row->pitch && row->height ? row->pitch * row->height : row->bytes;
        if (row->address < XT4_FRAME_WINDOW + XT4_FRAME_WINDOW_BYTES &&
            XT4_FRAME_WINDOW < row->address + bytes)
            return 0;
    }
    return XT4_STOCK_SLOT_FREE(row, argument);
}

/* In place of 0x02198fc0(layout) at its three calls, in stock's capture task. */
void xpp_osd_publish_xt4_set_layout(unsigned int layout)
{
    unsigned int tick;
    layout &= 0xffu;
    FM_XppOSDLayoutChanging_emit(&(const struct FM_XppOSDLayoutChanging){layout});
    if (xt4_layout_ours(layout)) {
        XT4_STOCK_SET_LAYOUT(layout);
        return;
    }
    __atomic_store_n(&xt4_window_leaving, 1u, __ATOMIC_SEQ_CST);
    for (tick = 0; tick < XT4_PAINT_WAIT_TICKS; ++tick) {
        if (xpp_osd_publish_try_lock()) {
            xpp_osd_publish_unlock();
            break;
        }
        (void)_tx_thread_sleep(1);
    }
    (void)__atomic_add_fetch(&xt4_window_given, 1u, __ATOMIC_ACQ_REL);
    XT4_STOCK_SET_LAYOUT(layout);
    __atomic_store_n(&xt4_window_leaving, 0u, __ATOMIC_RELEASE);
}

FM_HOOK_BL(0x0219a89c, xpp_osd_publish_xt4_slot_free);
FM_HOOK_BL(0x0219a980, xpp_osd_publish_xt4_slot_free);
FM_HOOK_BL(0x0219afbc, xpp_osd_publish_xt4_slot_free);
FM_HOOK_BL(0x021ef0a4, xpp_osd_publish_xt4_set_layout);
FM_HOOK_BL(0x021ef18c, xpp_osd_publish_xt4_set_layout);
FM_HOOK_BL(0x02214a70, xpp_osd_publish_xt4_set_layout);
