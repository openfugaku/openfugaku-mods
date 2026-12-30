#include "window.h"
#include "xpp_gl.h"
#include "fm_hook.h"
#include "gen/xpp_gl_target.generated.h"

extern volatile unsigned char ui_mode, ui_mode_pending;
extern void FM_xpp_gl_resume_lease_mode(void);
extern void FM_xpp_gl_observe_pool_reset(unsigned int, unsigned int, unsigned int, unsigned int);

#if XPP_GL_EVF_DOUBLE_BUFFER
#include "scanout.h"
#endif

static void FM_observe_mode(unsigned int next_mode)
{
#if XPP_GL_EVF_DOUBLE_BUFFER
    (void)FM_xpp_scanout_boot_ready();
#endif
    /* With a PLAY page, PLAY is a lease mode with its own graphics pool
     * lifetime: no lease crosses into or out of it. Without one, nothing
     * here differs from before. */
    const unsigned int mode = ui_mode;
    const int play_edge = FM_xpp_window_mode_allows_lease(XPP_UI_MODE_PLAY) &&
        (next_mode == XPP_UI_MODE_PLAY) != (mode == XPP_UI_MODE_PLAY);
    if (play_edge && mode == XPP_UI_MODE_PLAY) {
        FM_xpp_window_playback_return();
        /* A page's PLAY entry cover must not survive the mode change; its
         * exit cover does, until stock's REC redraw (window.c). */
        if (FM_XppGL_playbackExitCover() == 0) FM_XppGL_playbackEntryCover(0);
    }
    if (!FM_xpp_window_mode_allows_lease(next_mode) || play_edge)
        FM_XppGL_retireScanout(next_mode);
    else if (!FM_xpp_window_mode_allows_lease(ui_mode) || ui_mode_pending == XPP_UI_MODE_PLAY)
        FM_xpp_gl_resume_lease_mode();
}

/* Only the normal mode-change caller can hold a Focal lease. The boot
 * caller must run stock without observing a transition. */
#if defined(XPP_LONG_BRANCHES) || defined(XPP_GL_COMMIT_MODE_ENTRY)
extern const char ui_commit_running_frame_mode_return[];

int FM_xpp_commit_mode_entry(unsigned int *args)
{
    if (args[-1] == (unsigned int)ui_commit_running_frame_mode_return)
        FM_observe_mode(ui_mode_pending);
    return 0;
}
FM_HOOK_ENTRY_ARGS(ui_commit_pending_frame_mode, FM_xpp_commit_mode_entry);
#else
extern void ui_commit_pending_frame_mode(void);
extern void ui_commit_running_frame_mode_call(void);

static void FM_xpp_commit_mode(void)
{
    FM_observe_mode(ui_mode_pending);
    ui_commit_pending_frame_mode();
}
FM_HOOK_BL(ui_commit_running_frame_mode_call, FM_xpp_commit_mode);
#endif

void FM_xpp_set_mode(unsigned int mode, unsigned int unused1,
                    unsigned int unused2, unsigned int unused3)
{
    (void)unused1;
    (void)unused2;
    (void)unused3;
    FM_observe_mode((unsigned char)mode);
}
FM_ARM32_LONG_ENTRY_ARGS_OBSERVER(ui_camera_mode_set, FM_xpp_set_mode, XPP_GL_SET_MODE_ENTRY_WORD);
FM_HOOK_ENTRY_ARGS_OBSERVER(graphics_pool_reset, FM_xpp_gl_observe_pool_reset, XPP_GL_POOL_RESET_ENTRY_WORD);
