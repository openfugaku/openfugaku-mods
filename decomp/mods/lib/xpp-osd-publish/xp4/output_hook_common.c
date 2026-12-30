#include "fm_hook.h"
#include "xpp_osd_publish.h"
#include "../publish_internal.h"
#include "xp4_internal.h"

/* Shared XP4 output handlers and callback wrappers. Each body's stock facts are bound by its
 * target symbol map, so only the hook addresses and expected words live in the per-firmware
 * files (output_hook.c, output_hook_xt4_212.c, output_hook_xt30_201.c). */
extern volatile unsigned char ui_mode;
extern volatile const unsigned char * volatile vglib_current_output_descriptor;
extern void disp_osd_present_request(void);

/* Stock eglCopyBuffers, called once by the VGLIB OSD pass, vg_render_frame's BL, as
 * (display, surface, pixmap record). While an opaque full-screen page replaces the pixmap the
 * pass does not copy its own surface: the call answers EGL_TRUE and the pass goes on to present.
 * For the rear screen's 720x480 pixmap the call instead exports the page with the same stock
 * copy from the session's pixmap surface (xpp-gl-session), finished before the pass goes on;
 * any pixmap it does not fill is painted by the painter (publish.c). The call site is hooked,
 * never the function entry, so every other caller runs stock unmodified, and with no Focal layer
 * shown the call is stock's. */
#define EGL_TRUE 1u
extern int egl_copy_buffers(int display, unsigned int surface, unsigned int target);

int xpp_osd_publish_skip_copy_call(int display, unsigned int surface, unsigned int target)
{
    /* Pure pass-through to stock unless Focal output is active and published. */
    if (xpp_osd_publish_xp4_replaces_pixmap()) {
        xpp_osd_publish_xp4_gpu_export((unsigned int)display, (const unsigned int *)target);
        return (int)EGL_TRUE;
    }
    xpp_osd_publish_paint_invalidate();     /* stock may write the pixmap */
    return egl_copy_buffers(display, surface, target);
}

/* vglib_egl_unlock is the last call of the VGLIB OSD pass, reached after the pass's wait on
 * message 0xfefe: the shown callback posted it, or stock's 100 ms timeout ended the wait. Task
 * context, like the painter's own observer call. Wake the acknowledge once here, before the
 * unlock. */
extern int vglib_egl_unlock(void);

int xpp_osd_publish_pass_end_unlock(void)
{
    if (xpp_osd_publish_is_active() && xpp_osd_publish_mode_supported((unsigned int)ui_mode)) {
        xpp_osd_publish_recheck_pass_over(xpp_osd_publish_copied_sequence());
        xpp_osd_publish_output_observed((unsigned int)ui_mode);
    }
    return vglib_egl_unlock();
}

unsigned int xpp_osd_publish_xp4_output_key(void)
{
    const volatile unsigned char *descriptor = vglib_current_output_descriptor;
    if (!descriptor) return XPP_OSD_PUBLISH_OUTPUT_UNKNOWN;
    /* The stock first-byte reader answers 3 for a null descriptor and byte 0 otherwise; the
     * stock callback maps 2 to frame output 0 and every other value to frame output 1. */
    return descriptor[0] == 2u ? 0u : 1u;
}

void xpp_osd_publish_target_request_redraw(void)
{
    disp_osd_present_request();
}

int xpp_osd_publish_commit_hook(unsigned int *args)
{
    unsigned int mode;
    (void)args;
    /* These run from the display frame interrupt path for every stock screen. While Focal output
     * is inactive nothing is published, so they touch nothing: no atomics, no descriptor read. */
    if (!xpp_osd_publish_is_active()) return 0;
    mode = (unsigned int)ui_mode;
    if (xpp_osd_publish_mode_supported(mode))
        xpp_osd_publish_on_frame_commit(mode, xpp_osd_publish_xp4_output_key());
    return 0;
}

int xpp_osd_publish_shown_hook(unsigned int *args)
{
    unsigned int mode;
    (void)args;
    /* These run from the display frame interrupt path for every stock screen. While Focal output
     * is inactive nothing is published, so they touch nothing: no atomics, no descriptor read. */
    if (!xpp_osd_publish_is_active()) return 0;
    mode = (unsigned int)ui_mode;
    if (xpp_osd_publish_mode_supported(mode))
        xpp_osd_publish_on_frame_shown(mode, xpp_osd_publish_xp4_output_key());
    return 0;
}

/* The frame-ack callbacks are installed by pointer in the VGLIB pass: the stock
 * vglib_schedule_frame_ack_callback by one movw/movt pair, and the callback it registers,
 * vglib_frame_ack_callback, by another. Both pairs load r3. The pointers are replaced; the
 * stock entries stay unpatched. */
FM_CALLBACK_WRAPPER(xpp_osd_publish_commit_wrapper, xpp_osd_publish_commit_hook, vglib_schedule_frame_ack_callback)
FM_CALLBACK_WRAPPER(xpp_osd_publish_shown_wrapper, xpp_osd_publish_shown_hook, vglib_frame_ack_callback)
