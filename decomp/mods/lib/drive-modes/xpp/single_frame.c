/* Features' modes over the single-frame drive, with their artwork. */
#include <string.h>
#include "x70mod.h"
#include "xpp_menu_entries.h"
#include "xpp_icons.h"
#include "fm_bkt_modes.h"
#include "fm_drive_mode_records.h"

enum { AE_BKT = 0 };

extern const unsigned char focus_bkt_badge_gvff[], focus_bkt_badge_cell_gvff[], focus_bkt_mark_gvff[];
XPP_ICON(focus_bkt_badge, 150, 42, focus_bkt_badge_gvff);
XPP_ICON(focus_bkt_badge_cell, 52, 42, focus_bkt_badge_cell_gvff);
XPP_ICON(focus_bkt_mark, 36, 36, focus_bkt_mark_gvff);
static XPP_MENU_ICON_TEXT(focus_bkt_caption, "FOCUS BKT", XPP_ICON_WORD(focus_bkt_badge_cell));

/* FOCUS BKT is the one feature with artwork here. */
static struct FM_BktMode focus_bkt = {
    .name = "focus_bkt", .caption = "FOCUS BKT", .text = &focus_bkt_caption.label,
    .badge = XPP_ICON_WORD(focus_bkt_badge), .mark = XPP_ICON_WORD(focus_bkt_mark),
    .like = AE_BKT, .baseline = "s",
};

int FM_BktMode_registerSingleFrame(const char *name, void (*enter)(void), void (*leave)(void))
{
    if (strcmp(focus_bkt.name, name)) return -22;
    focus_bkt.enter = enter;
    focus_bkt.leave = leave;
    return FM_BktMode_register(&focus_bkt);
}

unsigned int FM_DriveModeRecord_icon(const struct x70_menu_item *item)
{
    (void)item;
    return XPP_ICON_WORD(focus_bkt_badge_cell);
}
