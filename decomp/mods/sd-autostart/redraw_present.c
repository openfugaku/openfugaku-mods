/* SdAutostart_redraw on bodies whose stock OSD presents only when stock content changes. The painters of
 * lib/menu/screen-overlays run inside that present (osd_present_display), so without a request the message is never
 * drawn on a still shooting screen:
 *   - X-Pro3 2.00: in an emulated install the present ran 6 times in 1.35e9 instructions and not once while the message
 *     was due, and on the camera (2026-12-04) the install ran with no message on screen;
 *   - X-S10 3.11: in the emulator (2026-12-29) an install, a removal and a refusal started from FUJIMOD/SETTINGS.JSN
 *     gave no frame at all from the message's start to its end.
 * The requests of lib/stock-display/xp4/framing/redraw.c, chosen by the same target facts:
 *   - disp_osd_present_request: one stock OSD pass (posts the present message to the graphic task). Stock copies its
 *     whole surface in it, so the pass after the message takes the band away;
 *   - osd_overlay_redraw_flag, where the target has it (XP4_OSD_OVERLAY_REDRAW, X-Pro3): the overlay OSD cycle asks for a
 *     full redraw (the OSD layer cleared and drawn again), so the band also goes when the message ends.
 * Called from the installer's stock timer task, at most every 250 ms while the message shows. */
#include "sd_autostart.h"

extern void disp_osd_present_request(void);
#ifdef XP4_OSD_OVERLAY_REDRAW
extern volatile unsigned char osd_overlay_redraw_flag;
#endif

void SdAutostart_redraw(void)
{
#ifdef XP4_OSD_OVERLAY_REDRAW
    osd_overlay_redraw_flag = 1;
#endif
    disp_osd_present_request();
}
