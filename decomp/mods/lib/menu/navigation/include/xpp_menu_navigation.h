#ifndef XPP_MENU_NAVIGATION_H
#define XPP_MENU_NAVIGATION_H
#include "xpp_menu_lists.h"

/* Native menu routes for mods that must open a named row (Focal's handoff
 * of an unhandled row). Every route follows live row
 * keys in the stock tables that the engine already serves; no cursor, saved
 * setting, menu header or stock checkpoint is written here. */
#define XPP_MENU_ROUTE_DEPTH 4u
struct xpp_menu_route {
    unsigned int tab, depth, keys[XPP_MENU_ROUTE_DEPTH];
    unsigned int icon;
};
/* X-T20 native REC tree: find an installed row by declaration key or stock
 * child-table identity. UI task only; a missing/hidden row refuses. Rows of
 * the SET UP tab are refused: opening them needs the native mode transition,
 * which this library does not perform. */
int xpp_menu_find_route(unsigned int key, const struct menu_table *child,
                         struct xpp_menu_route *route);
/* Open/close through native recording commands on posted UI callbacks.
 * Custom rows retain the menu engine's complete press/release policy.
 * Zero accepts a bounded asynchronous operation; negative refuses. An
 * unchanged native cursor cancels navigation. */
int xpp_menu_open_route(const struct xpp_menu_route *route);
/* Opens the shooting menu where stock opens it and moves nothing; `shown` runs once stock's menu takes keys. For a
 * page over the menu that needs no row: a route walks there row by row, on screen, for seconds. Answers as above. */
int xpp_menu_open_shown(void (*shown)(void));
int xpp_menu_close_native(void);
extern volatile int xpp_menu_navigation_status;
/* Nonzero while the menu on screen is the one a route opened: the opener
 * records stock's MENU command (0x20), so no MENU key reaches a front end that
 * draws the menu for that key (Focal on the X-T20). It takes that menu over and
 * follows the route's moves; the answer clears once stock's menu has closed.
 * UI task only. */
int xpp_menu_route_owned(void);
/* Nonzero while a route still moves the menu's cursors with stock commands (no
 * keys). A front end that owns the menu's focus follows stock each pass while
 * this holds, and once more after it drops (the route's last move). UI task
 * only. */
int xpp_menu_route_running(void);
#endif
