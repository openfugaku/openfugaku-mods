#include "fm_hook.h"

/* X-T30 2.01 hook site, bound by its target symbol map. The handler and callback wrapper are
 * shared in vg_skip_common.c; only this address and stock words are body-specific. */
extern void xpp_osd_publish_object_draw_wrapper(void);

/* vg_render_frame passes the callback as a pointer (movw/movt r0 at 0x010f2dd0); that pair is
 * replaced, the stock entry 0x010f2ef8 stays unpatched for every other caller. */
FM_HOOK_POINTER_REG(0x010f2dd0, "r0", xpp_osd_publish_object_draw_wrapper, 0xe3020ef8u, 0xe340010fu);
