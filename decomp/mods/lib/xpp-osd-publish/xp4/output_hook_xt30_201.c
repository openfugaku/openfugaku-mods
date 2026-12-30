#include "fm_hook.h"

/* X-T30 2.01 hook sites, bound by its target symbol map. The handlers and callback wrappers are
 * shared in output_hook_common.c; only these addresses and stock words are body-specific. */
extern void xpp_osd_publish_commit_wrapper(void);
extern void xpp_osd_publish_shown_wrapper(void);
extern int xpp_osd_publish_skip_copy_call(int display, unsigned int surface, unsigned int target);
extern int xpp_osd_publish_pass_end_unlock(void);

/* vglib_schedule_frame_ack_callback (0x010f2cf0) is loaded by the movw/movt pair at 0x010f3830,
 * and the callback it registers, vglib_frame_ack_callback (0x010f2d50), by the pair at
 * 0x010f2d1c. Both pairs load r3. egl_copy_buffers is called from 0x010f2e00 and
 * vglib_egl_unlock from 0x010f3894. The pointers and call sites are replaced; stock entries stay
 * unpatched. */
FM_HOOK_POINTER_REG(0x010f3830, "r3", xpp_osd_publish_commit_wrapper, 0xe3023cf0u, 0xe340310fu);
FM_HOOK_POINTER_REG(0x010f2d1c, "r3", xpp_osd_publish_shown_wrapper, 0xe3023d50u, 0xe340310fu);
FM_HOOK_BL(0x010f2e00, xpp_osd_publish_skip_copy_call);
FM_HOOK_BL(0x010f3894, xpp_osd_publish_pass_end_unlock);
