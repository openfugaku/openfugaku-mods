/* lib/live-view-handoff: the one entry hook on lv_display_prepare (README.md). */
#pragma GCC target("general-regs-only")   /* interrupt context: no NEON/VFP registers */
#include <stddef.h>

#include "x70mod.h"
#include "fm_hook.h"
#include "fm_event.h"
#include "../include/xpp_live_view_handoff.h"

FM_EVENT_DEFINE(FM_XppLiveViewObserved);
FM_EVENT_DEFINE(FM_XppLiveViewStream);
FM_EVENT_DEFINE(FM_XppLiveViewGrayAsked);

extern int xpp_live_view_present(unsigned int *args) __attribute__((weak));
extern __typeof__(xpp_live_view_paint) xpp_live_view_paint __attribute__((weak));

int FM_XppLiveView_streamGray(void)
{
    int gray = 0;
    const struct FM_XppLiveViewGrayAsked asked = { &gray };
    FM_XppLiveViewGrayAsked_emit(&asked);
    return gray;
}

_Static_assert(offsetof(struct FM_XppLiveViewFrame, offset) == 0x2c, "Stock descriptor layout");

#ifdef XPP_PEAKING_CALLER_RETURN
#define HANDOFF_CALLER ((unsigned int)XPP_PEAKING_CALLER_RETURN)
#else
/* The X-E3's two stock payload selectors publish different caller addresses. */
extern char lv_display_prepare_caller_return[];
#define HANDOFF_CALLER ((unsigned int)lv_display_prepare_caller_return)
#endif

int xpp_live_view_handoff(unsigned int *args)
{
    int presented = 0;

    if (args[-1] != HANDOFF_CALLER)
        return 0;
    uintptr_t stock_address = ((const struct FM_XppLiveViewFrame *)args[1])->address;
    struct FM_XppLiveViewPaintRoute paint = {0, FM_XppLiveViewPaint_STOCK};
    if (xpp_live_view_present)
        presented = xpp_live_view_present(args);
    const struct FM_XppLiveViewObserved observed = {args, presented};
    FM_XppLiveViewObserved_emit(&observed);
    const struct FM_XppLiveViewStream stream = {args, stock_address, presented, &paint};
    FM_XppLiveViewStream_emit(&stream);
    if (xpp_live_view_paint)
        xpp_live_view_paint(args, presented, &paint);
    return 0;                           /* stock always runs with args[0..3] */
}
FM_HOOK_ENTRY_ARGS(lv_display_prepare, xpp_live_view_handoff);
