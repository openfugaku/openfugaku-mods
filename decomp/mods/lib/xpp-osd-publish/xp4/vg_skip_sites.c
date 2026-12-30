#include "fm_hook.h"

/* XP4 vector-draw hook site from target defines, for bodies whose vg_render_frame passes the object
 * draw callback in r0 by a movw/movt pair, as on the X-T30 2.01 (vg_skip_xt30_201.c). The pair is
 * replaced; the stock callback stays unpatched for every other caller. The handler and callback
 * wrapper are shared in vg_skip_common.c. */
#if !defined(XP4_OSD_DRAW_OBJECT_SITE) || !defined(XP4_OSD_DRAW_OBJECT_WORD) \
    || !defined(XP4_OSD_DRAW_OBJECT_NEXT_WORD)
#error "xpp-osd-publish/xp4/vg_skip_sites.c needs the target's XP4_OSD_DRAW_OBJECT_* defines"
#endif

extern void xpp_osd_publish_object_draw_wrapper(void);

FM_HOOK_POINTER_REG(XP4_OSD_DRAW_OBJECT_SITE, "r0", xpp_osd_publish_object_draw_wrapper,
                    XP4_OSD_DRAW_OBJECT_WORD, XP4_OSD_DRAW_OBJECT_NEXT_WORD);
