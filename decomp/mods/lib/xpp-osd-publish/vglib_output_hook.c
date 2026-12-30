#if defined(__arm__)
#pragma GCC target("general-regs-only")
#endif
#ifdef XPP_OSD_PUBLISH_CRUMBS
#include "xt20_crumbs.h"
#endif
#include <stdint.h>
#include "fm_hook.h"
#include "publish_internal.h"
#include "xpp_osd_publish.h"
#include "xpp_osd_output.h"
#if defined(__arm__)
#include "gen/xpp_osd_publish_target.generated.h"
#endif

_Static_assert(XPP_OSD_PUBLISH_PLAYBACK_SCREEN_FIRST <= XPP_OSD_PUBLISH_PLAYBACK_SCREEN_LAST &&
               XPP_OSD_PUBLISH_PLAYBACK_SCREEN_LAST <= 0xffffu,
               "stock playback screen bounds must be ordered halfwords");

/* Target facts bind this stock entry and its checked first instruction. */
extern volatile unsigned char ui_mode;
extern volatile const unsigned char * volatile vglib_current_output_descriptor;
extern unsigned char disp_output_descriptor_first_byte(
    const volatile unsigned char *descriptor);
extern void disp_osd_present_request(void);
extern volatile unsigned short osd_current_screen;
extern void FM_XppGL_stockPlaybackOutput(unsigned int base)
    __attribute__((weak));

extern void FM_XppGL_stockPlayPass(void) __attribute__((weak));
extern void FM_XppGL_stockWindowOutput(unsigned int base, unsigned int mode,
    unsigned int screen) __attribute__((weak));
/* A page provider covers stock's PLAY entry: the pass is staged but nothing
 * of it is presented, so it must not replace the playback handoff either. */
extern int FM_XppGL_playbackEntryCovered(void) __attribute__((weak));

FM_EVENT_DEFINE(FM_XppOSDOutput);

#define XPP_OSD_MODE_REC 3u
#define XPP_OSD_MODE_PLAY 4u
#define XPP_OSD_MODE_SETUP_REC 5u
#define XPP_OSD_MODE_SETUP_PLAY 6u

enum {
    XPP_OSD_OUTPUT_EVF = 0,
    XPP_OSD_OUTPUT_LCD = 1,
};

static int xpp_osd_publish_mode_supported(unsigned int mode)
{
    return mode == XPP_OSD_MODE_REC || mode == XPP_OSD_MODE_SETUP_REC;
}

static unsigned int xpp_osd_publish_current_output_key(void)
{
    const volatile unsigned char *descriptor = vglib_current_output_descriptor;
    if (!descriptor) return XPP_OSD_PUBLISH_OUTPUT_UNKNOWN;
    /* The stock callback maps descriptor byte 2 to frame output 0 and every
     * other byte to frame output 1. Preserve its selector without changing
     * screen-selection policy. */
    return disp_output_descriptor_first_byte(descriptor) == 2u ?
        XPP_OSD_OUTPUT_EVF : XPP_OSD_OUTPUT_LCD;
}

void xpp_osd_publish_target_request_redraw(void)
{
    /* The display driver's own present request: it posts a message to the
     * graphics task, which asks the VGLIB task for one stock OSD pass. */
    disp_osd_present_request();
}

static int xpp_osd_publish_output(uintptr_t *args)
{
    unsigned int mode = (unsigned int)ui_mode;
    if (!xpp_osd_publish_mode_supported(mode)) {
#if defined(XPP_OSD_PUBLISH_EXTERNAL_STAGING) && defined(XPP_OSD_PUBLISH_PREMULTIPLIED_BGRA)
        /* A mode switch between the native paint and configure callbacks
         * must consume the replacement marker, even outside REC. */
        (void)xpp_osd_publish_on_stock_output(mode, args[2], XPP_OSD_PUBLISH_OUTPUT_UNKNOWN, 0, 0);
#endif
        if (mode == XPP_OSD_MODE_PLAY && FM_XppGL_stockPlayPass) FM_XppGL_stockPlayPass();
        if ((mode == XPP_OSD_MODE_PLAY || mode == XPP_OSD_MODE_SETUP_PLAY) &&
            FM_XppGL_stockPlaybackOutput) {
            const unsigned short screen = osd_current_screen;
            /* A REC draw can still finish in PLAY, including while stock
             * switches display descriptors. A PLAY screen identifies the
             * staged scene. The window commit checks which base was used. */
            if (screen >= XPP_OSD_PUBLISH_PLAYBACK_SCREEN_FIRST &&
                screen <= XPP_OSD_PUBLISH_PLAYBACK_SCREEN_LAST &&
                !(FM_XppGL_playbackEntryCovered && FM_XppGL_playbackEntryCovered()))
                FM_XppGL_stockPlaybackOutput(args[2]);
        }
        return 0;
    }
    if (FM_XppGL_stockWindowOutput)
        FM_XppGL_stockWindowOutput(args[2], mode, osd_current_screen);
    xpp_osd_publish_redraw_complete();
    {
        /* Stock's record starts with packed width and height halfwords. */
        const uint16_t *layer = (const uint16_t *)args[1];
        struct FM_XppOSDOutput output = { mode, args[2], layer ? layer[0] : 0, layer ? layer[1] : 0, 0 };
        output.composited = (unsigned int)xpp_osd_publish_on_stock_output(mode, args[2],
            xpp_osd_publish_current_output_key(), (uint16_t)output.width, (uint16_t)output.height);
        xpp_osd_publish_output_observed(mode);
        FM_XppOSDOutput_emit(&output);
    }
    return 0;
}
int xpp_osd_publish_output_hook(uintptr_t *args)
{
#ifdef XPP_OSD_PUBLISH_CRUMBS
    xt20_crumb(15u, 0u);
#endif
    int result = xpp_osd_publish_output(args);
#ifdef XPP_OSD_PUBLISH_CRUMBS
    xt20_crumb(15u, 1u);
#endif
    return result;
}


/* Returning zero preserves the displaced push and resumes the stock function
 * at +4 after the staging frame has been composited into args[2]. */
FM_HOOK_ENTRY_ARGS(vglib_output_layer_configure, xpp_osd_publish_output_hook);

/* Display acknowledgement. Both stock callbacks run from the display frame
 * interrupt path; the handlers only update this library's records, in REC and
 * SETUP_REC, and always resume the stock body. */
int xpp_osd_publish_commit_hook(unsigned int *args)
{
    unsigned int mode = (unsigned int)ui_mode;
    (void)args;
    if (xpp_osd_publish_mode_supported(mode))
        xpp_osd_publish_on_frame_commit(mode,
            xpp_osd_publish_current_output_key());
    return 0;
}

int xpp_osd_publish_shown_hook(unsigned int *args)
{
    unsigned int mode = (unsigned int)ui_mode;
    (void)args;
    if (xpp_osd_publish_mode_supported(mode))
        xpp_osd_publish_on_frame_shown(mode,
            xpp_osd_publish_current_output_key());
    return 0;
}

FM_HOOK_ENTRY_ARGS(vglib_schedule_frame_ack_callback, xpp_osd_publish_commit_hook);
FM_HOOK_ENTRY_ARGS(vglib_frame_ack_callback, xpp_osd_publish_shown_hook);
