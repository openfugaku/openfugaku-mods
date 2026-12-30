/* When the headroom view may change, and the refresh through stock's own live color service: the same on
 * X-Processor Pro and 4. */
#include "x70mod.h"
#include "x70_menu.h"
#include "xpp_live_color.h"
#include "../../include/fm_development_headroom.h"
#include "../../include/target/fm_development_headroom_provider.h"

extern volatile unsigned char ui_capture_state, ui_capture_block, raw_backup_flag;

int FM_Development_refreshHeadroomView(void) { return film_live_request_refresh(); }

bool FM_Development_headroomViewReady(void)
{
    unsigned int capture = READ(ui_capture_state);
    return FM_Development_headroomAllowed() && x70_menu_rec_without_active_menu() &&
        (capture == 0 || capture == 2) &&
        READ(ui_capture_block) == 0 && READ(raw_backup_flag) == 0;
}
