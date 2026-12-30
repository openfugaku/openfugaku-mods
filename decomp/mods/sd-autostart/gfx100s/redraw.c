/* SdAutostart_redraw on the GFX100S 2.13: request a stock OSD present while the
 * foreground progress/outcome band is visible, and refresh the stock menu page once the
 * message clears so the band disappears and the BOOT SETUP row shows the final state.
 * Called from the installer's stock timer task, at most every 250 ms. */
#include "x70_menu.h"
#include "../sd_autostart.h"

extern void disp_osd_present_request(void);

void SdAutostart_redraw(void)
{
    if (!SdAutostart_messageVisible()) x70_menu_redraw();
    disp_osd_present_request();
}
