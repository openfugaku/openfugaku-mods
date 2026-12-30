#include "fm_hook.h"

/* X-T4 2.12 hook site, bound by its target symbol map. The handler and callback wrapper are
 * shared in vg_skip_common.c; only this address and stock words are body-specific. */
extern void xpp_osd_publish_object_draw_wrapper(void);

/* vg_render_frame passes the callback as a pointer (movw/movt r0 at 0x012468f4); that pair is
 * replaced, the stock entry stays unpatched for every other caller. */
FM_HOOK_POINTER_REG(0x012468f4, "r0", xpp_osd_publish_object_draw_wrapper, 0xe3060a1cu, 0xe3400124u);
