#ifndef FOCALIZED_XPP_ROOT_MENU_H
#define FOCALIZED_XPP_ROOT_MENU_H

/* The XPP Focal root (root.c) and the menu each body presents under it, selected per body
 * in mod.json: the shared Focal menu tree over the body's native tabs (root_menu_tree.c,
 * X-T20, X-T2, X-E3), or stock's menu with the mods on their own page (root_menu_page.c,
 * X100F, X-Pro2). */

#include "focal_list_page.h"
#include "focal_theme_assets.h"

struct Focal_Event;
struct Focal_Row;

enum xpp_focal_view {
    XPP_FOCAL_VIEW_STOCK,
    XPP_FOCAL_VIEW_RECIPE_QR,
    XPP_FOCAL_VIEW_REPORT,
    XPP_FOCAL_VIEW_Q,
    XPP_FOCAL_VIEW_Q_EDIT,
    XPP_FOCAL_VIEW_FILM_EDITOR,
    XPP_FOCAL_VIEW_RECIPE_EDITOR,
    XPP_FOCAL_VIEW_TONE_CURVE,
    XPP_FOCAL_VIEW_RECEIVE,
    XPP_FOCAL_VIEW_LIVE_PICKER,
    XPP_FOCAL_VIEW_MIRROR,
    XPP_FOCAL_VIEW_TREE,
};

/* What the page shows (root.c). */
enum xpp_focal_view xpp_focal_view(void);

/* The menu's view where no other screen of the root claims the page: the tree, its mirror of
 * a stock table, or XPP_FOCAL_VIEW_STOCK. */
enum xpp_focal_view xpp_focal_menu_view(void);
/* Whether the shown view is the menu's aspect picker over live view. */
int xpp_focal_menu_aspect_picker(enum xpp_focal_view view);
/* Whether the shown view is the menu's live effect picker over live view. */
int xpp_focal_menu_effect_picker(enum xpp_focal_view view);
/* A body's own notice drawn over the menu; 1 while it is up. Selected per body by
 * mod.json sources: xt20_lut_ui.c on the X-T20, xpp/body_notice_none.c elsewhere. */
int xpp_focal_body_notice_screen(void);
/* Draw the menu in the page's list layer: the tree before the root's own view, the stock
 * mirror as the view, the tree's option list after it. */
void xpp_focal_menu_tree_screen(enum xpp_focal_view view);
void xpp_focal_menu_mirror_screen(void);
void xpp_focal_menu_options_screen(enum xpp_focal_view view);
/* The page opens, places its first top-level row (1 when the menu placed it, 0 for stock's
 * cursor; `route_running` while a native menu route moves stock), and closes. */
void xpp_focal_menu_opening(void);
void xpp_focal_menu_row_done(void);
int xpp_focal_menu_place_opening(int route_running);
void xpp_focal_menu_closing(void);
/* Stock's table stays parked beneath a section opened entirely by Focal.
 * Grouped shooting rows use the direct activation route rather than treePush. */
void xpp_focal_menu_section_park(const void *table);
int xpp_focal_menu_parked(const void *table);
/* OK kept the open section's value and closes it. */
void xpp_focal_menu_section_done(void);
/* Stock reached the tab Focal shows, in its UI mode: open the page whose row was pressed
 * while stock was still switching. */
void xpp_focal_menu_stock_arrived(void);
/* 1 once after the SD card's MY MENU arrives or goes: the rows are laid out again. */
int xpp_focal_menu_rows_loaded(void);
/* The menu takes a mapped key or dial event first: 1 when it did. */
int xpp_focal_menu_key(struct Focal_Event *event, unsigned int phase);
/* Whether the menu tree can run Focal's held vertical key repeat. */
int xpp_focal_menu_can_repeat(void);
/* Dispatch one synthetic vertical repeat step inside root->step(): 1 taken,
 * 0 not taken, -1 busy. */
int xpp_focal_menu_repeat_step(struct Focal_Event *event);
/* Reseed the mounted menu tree from stock after an external route jump. */
void xpp_focal_tree_reseed(void);
/* The focused row is one the shared live picker serves. */
int xpp_focal_menu_live_picker_focused(void);
/* My Menu is empty: open USER SETTING through stock's section handoff. */
void xpp_focal_menu_open_my_setting(void);
/* An asset the menu resolves itself: 1 with `out` set. */
int xpp_focal_menu_asset(enum Focal_AssetRole role, struct Focal_ResolvedAsset *out);

/* Root state and actions the menu shares (root.c). */
extern unsigned int xpp_focal_hidden;
extern unsigned int xpp_focal_own_ready;
extern unsigned int xpp_focal_q_mode;
extern unsigned int xpp_focal_qedit_mode;
extern struct Focal_Row xpp_focal_confirm_row;
void xpp_focal_input_sound(void);
void xpp_focal_dispatch_sound(void);
void xpp_focal_steer_tab(void);
void xpp_focal_steer_now(void);
void xpp_focal_close_stock(void);
void xpp_focal_close_requested(void);
void xpp_focal_own_section_back(void);

#endif
