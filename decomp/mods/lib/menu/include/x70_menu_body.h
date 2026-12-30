#ifndef X70_MENU_BODY_H
#define X70_MENU_BODY_H
/* Shared menu logic that a body adapter (lib/menu/<target>, selected in
 * lib.json target_libs) wires into its own stock call sites. A body without
 * the adapter keeps stock's behavior there. */

/* The option stock's option action should complete: a close (action 2) over a
 * leased card root becomes the stock list's (input.c). */
int x70_menu_close_option(int action, int option);
/* 1 when stock's poll tick should redraw a list ascent no render has drawn
 * (overlay.c). */
int x70_menu_overlay_tick_forces(void);
/* 1 while stock's UI task dispatches a packet that was an x70_menu_post:
 * the dispatch carries the menu's own work, no person's input, until the
 * next packet read (input.c). */
int x70_menu_dispatch_is_post(void);
#endif
