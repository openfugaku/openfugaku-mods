#include "fm_hook.h"
#include "xp4_internal.h"

/* Shared XP4 object-draw handler and callback wrapper. Each body's stock facts are bound by its
 * target symbol map, so only the hook address and expected words live in the per-firmware files
 * (vg_skip.c, vg_skip_xt4_212.c, vg_skip_xt30_201.c). */
extern volatile unsigned int vg_draw_result;

/* vg_draw_object is the per-object draw callback of vg_render_frame; it ORs its results into
 * vg_draw_result, which the pass returns to osd_present_display (nonzero lets the frame present).
 * While an opaque Focal frame replaces the display pixmap the stock objects are never seen, so the
 * callback answers "drawn" and a nonzero return ends the object walk. */
int xpp_osd_publish_skip_object_draw_hook(unsigned int *args)
{
    if (!xpp_osd_publish_xp4_replaces_pixmap()) return 0;
    vg_draw_result = 1u;
    args[0] = 1u;
    return 1;
}

/* vg_render_frame passes the callback as a pointer; that movw/movt pair is replaced by the body's
 * hook site, leaving the stock entry unpatched for every other caller. */
FM_CALLBACK_WRAPPER(xpp_osd_publish_object_draw_wrapper, xpp_osd_publish_skip_object_draw_hook, vg_draw_object)
