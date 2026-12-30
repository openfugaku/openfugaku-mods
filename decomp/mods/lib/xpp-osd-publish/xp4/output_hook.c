#include "fm_hook.h"

/* X-T3 5.11 hook sites, bound by its target symbol map. The handlers and callback wrappers are
 * shared in output_hook_common.c; only these addresses and stock words are body-specific. */
extern void xpp_osd_publish_commit_wrapper(void);
extern void xpp_osd_publish_shown_wrapper(void);
extern int xpp_osd_publish_skip_copy_call(int display, unsigned int surface, unsigned int target);
extern int xpp_osd_publish_pass_end_unlock(void);

/* vglib_schedule_frame_ack_callback (0x011049e8) is loaded by the movw/movt pair at 0x01105528,
 * and the callback it registers, vglib_frame_ack_callback (0x01104a48), by the pair at
 * 0x01104a14. Both pairs load r3. egl_copy_buffers is called from 0x01104af8 and
 * vglib_egl_unlock from 0x0110558c. The pointers and call sites are replaced; stock entries stay
 * unpatched. */
FM_HOOK_POINTER_REG(0x01105528, "r3", xpp_osd_publish_commit_wrapper, 0xe30439e8u, 0xe3403110u);
FM_HOOK_POINTER_REG(0x01104a14, "r3", xpp_osd_publish_shown_wrapper, 0xe3043a48u, 0xe3403110u);
FM_HOOK_BL(0x01104af8, xpp_osd_publish_skip_copy_call);
FM_HOOK_BL(0x0110558c, xpp_osd_publish_pass_end_unlock);
