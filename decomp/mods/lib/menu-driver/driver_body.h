/* What a body's driver library (lib/menu-driver/<target>) supplies to
 * driver.c: stock's key codes and key queue, its menu cursor, and the routes
 * between its menu roots. */
#ifndef X70_MENU_DRIVER_BODY_H
#define X70_MENU_DRIVER_BODY_H

#include "include/x70_menu_driver.h"

/* The camera's code of a driver key, 0 for none. */
unsigned int x70_menu_driver_body_key(enum x70_menu_driver_key key);
/* Queue key event `code` (press or release) to stock: 0, or nonzero refused. */
int x70_menu_driver_body_send(unsigned int code, int release);
/* Whether stock takes a key now. Its handlers drop keys that arrive while it
 * is not ready, so the driver holds every key until this reads nonzero. */
int x70_menu_driver_body_ready(void);
/* Let stock's other tasks run before readiness is read again. */
void x70_menu_driver_body_yield(void);

/* Stock's menu cursor: whether a menu is open, the node it shows, its row
 * (raw child index), its depth below the category rail and a row's status
 * (0 or 1 enabled, 2 disabled, 3 hidden). */
int x70_menu_driver_body_active(void);
const struct x70_menu_node *x70_menu_driver_body_node(void);
unsigned int x70_menu_driver_body_row(void);
unsigned int x70_menu_driver_body_depth(void);
int x70_menu_driver_body_row_status(unsigned int row);
/* Move the cursor of `node` to its next row, synchronously: 0 refused. */
int x70_menu_driver_body_step(const struct x70_menu_node *node);
/* Whether a cursor key onto row `row` of `node` makes stock write the row's
 * value to the list's setting; x70_menu_driver_body_step does not. */
int x70_menu_driver_body_key_writes(const struct x70_menu_node *node, unsigned int row);

/* A route to a menu root through stock's category rail: the menu context
 * stock is in once there, the rail row of the root's tab and the key that
 * moves along the rail toward it. */
struct x70_menu_driver_root_route {
    const struct x70_menu_node *root;
    unsigned int context, tab_row;
    enum x70_menu_driver_key direction;
};
const struct x70_menu_driver_root_route *x70_menu_driver_body_route(
    const struct x70_menu_node *root);
/* Stock's menu context now. */
unsigned int x70_menu_driver_body_context(void);
/* Whether the rail for `route` can take keys: 0 ready, 1 still settling,
 * 2 settled without its menu, which CONFIRM reopens (on the rail or at the
 * root itself). */
int x70_menu_driver_body_rail_settling(const struct x70_menu_driver_root_route *route);

#endif
