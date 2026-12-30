/* The live view's drive icon while a mod drive mode is in use.
 *
 * Stock draws the icon in three layouts (LCD, viewfinder, dual view), each at
 * its own places and none on S. Those three drawings are told CL, whatever the
 * baseline, and CL's picture is the mode's. Every layout then shows the mode
 * where stock shows a drive. */
#include "x70mod.h"
#include "fm_hook.h"
#include "dial.h"

extern volatile unsigned char ui_mode, menu_open;
extern unsigned long long osd_setp_get64(unsigned int property);
extern const void *icon_data(unsigned int icon);
enum { MODE_REC = 3 };

static unsigned int mark(void) { return ui_mode == MODE_REC && !menu_open ? bkt_mode_mark() : 0; }

static unsigned long long drive_of_icon(unsigned int property)
{
    return mark() ? XPP_OSD_DRIVE_CL : osd_setp_get64(property);
}
extern char osd_drive_icon_lcd_site[], osd_drive_icon_evf_site[], osd_drive_icon_dual_site[];
FM_HOOK_BL_SITE(osd_drive_icon_lcd_site, drive_of_icon);
FM_HOOK_BL_SITE(osd_drive_icon_evf_site, drive_of_icon);
FM_HOOK_BL_SITE(osd_drive_icon_dual_site, drive_of_icon);

static const void *picture(unsigned int icon)
{
    unsigned int own = icon == XPP_ICON_DRIVE_CL ? mark() : 0;
    return icon_data(own ? own : icon);
}
extern char osd_icon_data_site[];
FM_HOOK_BL_SITE(osd_icon_data_site, picture);
