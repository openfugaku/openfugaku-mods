#include "fm_hook.h"

/* XP4 output hook sites from target defines, for bodies whose OSD present path has the X-T30 2.01
 * shape (output_hook_xt30_201.c): the commit and shown callbacks are loaded into r3 by movw/movt pairs,
 * and egl_copy_buffers and vglib_egl_unlock are called by BL. A target supplies each site and the stock
 * words found there (tools.bringup.locators.xp4_focal_graphics_abi, hook_sites); the handlers and
 * callback wrappers are shared in output_hook_common.c. The pointers and call sites are replaced;
 * stock entries stay unpatched. */
#if !defined(XP4_OSD_COMMIT_CALLBACK_SITE) || !defined(XP4_OSD_COMMIT_CALLBACK_WORD) \
    || !defined(XP4_OSD_COMMIT_CALLBACK_NEXT_WORD) || !defined(XP4_OSD_SHOWN_CALLBACK_SITE) \
    || !defined(XP4_OSD_SHOWN_CALLBACK_WORD) || !defined(XP4_OSD_SHOWN_CALLBACK_NEXT_WORD) \
    || !defined(XP4_OSD_COPY_BUFFERS_CALL) || !defined(XP4_OSD_PASS_END_UNLOCK_CALL)
#error "xpp-osd-publish/xp4/output_hook_sites.c needs the target's XP4_OSD_* hook-site defines"
#endif

extern void xpp_osd_publish_commit_wrapper(void);
extern void xpp_osd_publish_shown_wrapper(void);
extern int xpp_osd_publish_skip_copy_call(int display, unsigned int surface, unsigned int target);
extern int xpp_osd_publish_pass_end_unlock(void);

FM_HOOK_POINTER_REG(XP4_OSD_COMMIT_CALLBACK_SITE, "r3", xpp_osd_publish_commit_wrapper,
                    XP4_OSD_COMMIT_CALLBACK_WORD, XP4_OSD_COMMIT_CALLBACK_NEXT_WORD);
FM_HOOK_POINTER_REG(XP4_OSD_SHOWN_CALLBACK_SITE, "r3", xpp_osd_publish_shown_wrapper,
                    XP4_OSD_SHOWN_CALLBACK_WORD, XP4_OSD_SHOWN_CALLBACK_NEXT_WORD);
FM_HOOK_BL(XP4_OSD_COPY_BUFFERS_CALL, xpp_osd_publish_skip_copy_call);
FM_HOOK_BL(XP4_OSD_PASS_END_UNLOCK_CALL, xpp_osd_publish_pass_end_unlock);
