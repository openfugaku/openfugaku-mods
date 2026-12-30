/* The XPP Focal root's menu where stock keeps the REC and SET UP menu (X100F 2.12, X-Pro2 5.11):
 * the mods are on their own page, so the root shows no menu tree, mirror or option list of
 * its own. The X-T20 family's tree is root_menu_tree.c; root_menu.h is the interface. */
#include "root_menu.h"

enum xpp_focal_view xpp_focal_menu_view(void)
{
    return XPP_FOCAL_VIEW_STOCK;
}

int xpp_focal_menu_aspect_picker(enum xpp_focal_view view)
{
    (void)view;
    return 0;
}

int xpp_focal_menu_effect_picker(enum xpp_focal_view view)
{
    (void)view;
    return 0;
}

void xpp_focal_menu_tree_screen(enum xpp_focal_view view)
{
    (void)view;
}

void xpp_focal_menu_mirror_screen(void) {}

void xpp_focal_menu_options_screen(enum xpp_focal_view view)
{
    (void)view;
}

void xpp_focal_menu_opening(void) {}
void xpp_focal_menu_row_done(void) {}

int xpp_focal_menu_place_opening(int route_running)
{
    (void)route_running;
    return 0;
}

void xpp_focal_menu_closing(void) {}

void xpp_focal_menu_section_park(const void *table) { (void)table; }

int xpp_focal_menu_parked(const void *table)
{
    (void)table;
    return 0;
}

void xpp_focal_menu_section_done(void)
{
    xpp_focal_own_section_back();
}

void xpp_focal_menu_stock_arrived(void) {}
int xpp_focal_menu_rows_loaded(void) { return 0; }

int xpp_focal_menu_key(struct Focal_Event *event, unsigned int phase)
{
    (void)event;
    (void)phase;
    return 0;
}

int xpp_focal_menu_can_repeat(void)
{
    return 0;
}

int xpp_focal_menu_repeat_step(struct Focal_Event *event)
{
    (void)event;
    return 0;
}

void xpp_focal_tree_reseed(void) {}

int xpp_focal_menu_live_picker_focused(void)
{
    return 0;
}

int xpp_focal_menu_asset(enum Focal_AssetRole role, struct Focal_ResolvedAsset *out)
{
    (void)role;
    (void)out;
    return 0;
}

void xpp_focal_menu_open_my_setting(void)
{
}
