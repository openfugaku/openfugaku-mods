#include "fm_hook.h"

/* X-T4 2.12 hook sites, bound by its target symbol map. The handlers and callback wrappers are
 * shared in output_hook_common.c; only these addresses and stock words are body-specific. */
extern void xpp_osd_publish_commit_wrapper(void);
extern void xpp_osd_publish_shown_wrapper(void);
extern int xpp_osd_publish_skip_copy_call(int display, unsigned int surface, unsigned int target);
extern int xpp_osd_publish_pass_end_unlock(void);

/* Each frame-ack pair loads r3: the pair at 0x0124735c materializes 0x01246814 and the pair at
 * 0x01246840 materializes 0x01246874. egl_copy_buffers is called from 0x01246924 and
 * vglib_egl_unlock from 0x012473c0. The pointers and call sites are replaced; stock entries stay
 * unpatched. */
FM_HOOK_POINTER_REG(0x0124735c, "r3", xpp_osd_publish_commit_wrapper, 0xe3063814u, 0xe3403124u);
FM_HOOK_POINTER_REG(0x01246840, "r3", xpp_osd_publish_shown_wrapper, 0xe3063874u, 0xe3403124u);
FM_HOOK_BL(0x01246924, xpp_osd_publish_skip_copy_call);
FM_HOOK_BL(0x012473c0, xpp_osd_publish_pass_end_unlock);
