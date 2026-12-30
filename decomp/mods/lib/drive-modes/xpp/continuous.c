/* Features' modes over the slow continuous drive, with their artwork. */
#include <string.h>
#include "x70mod.h"
#include "xpp_menu_entries.h"
#include "xpp_icons.h"
#include "fm_bkt_modes.h"
#include "fm_drive_mode_records.h"

enum { AE_BKT = 0 };

extern const unsigned char software_nd_badge_gvff[], software_nd_badge_cell_gvff[], software_nd_mark_gvff[];
XPP_ICON(software_nd_badge, 150, 42, software_nd_badge_gvff);
XPP_ICON(software_nd_badge_cell, 52, 42, software_nd_badge_cell_gvff);
XPP_ICON(software_nd_mark, 36, 36, software_nd_mark_gvff);
static XPP_MENU_ICON_TEXT(software_nd_caption, "SOFTWARE ND", XPP_ICON_WORD(software_nd_badge_cell));

/* SOFTWARE ND is the one feature with artwork here. */
static struct FM_BktMode software_nd = {
    .name = "software_nd", .caption = "SOFTWARE ND", .text = &software_nd_caption.label,
    .badge = XPP_ICON_WORD(software_nd_badge), .mark = XPP_ICON_WORD(software_nd_mark),
    .like = AE_BKT, .baseline = "cl",
};

int FM_BktMode_registerContinuous(const char *name, void (*enter)(void), void (*leave)(void))
{
    if (strcmp(software_nd.name, name)) return -22;
    software_nd.enter = enter;
    software_nd.leave = leave;
    return FM_BktMode_register(&software_nd);
}

unsigned int FM_DriveModeRecord_continuousIcon(const struct x70_menu_item *item)
{
    (void)item;
    return XPP_ICON_WORD(software_nd_badge_cell);
}
