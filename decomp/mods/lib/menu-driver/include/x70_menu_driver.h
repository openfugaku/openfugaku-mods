/* lib/menu-driver: moves stock's menu to a page and row, sends it keys and
 * reports arrival. An app uses it only to switch to stock: it positions stock's menu
 * at the row whose screen stock then shows, and puts stock's cursor back
 * when the app takes the display again. Actions themselves are completed by
 * stock routine calls, never through this driver.
 *
 * Everything runs on the UI task. Every key goes out only once stock is ready
 * to take it (its body's readiness); until then the driver holds it. Operations
 * that send a key return X70_MENU_DRIVER_WAITING; the driver wakes its caller
 * through `wake` once stock has processed the key (its menu queue, then its
 * scene queue), and the caller calls the same operation again. The camera's
 * own facts (key codes, cursor words, readiness, root routes) are its body
 * library, menu-driver/<target>. */
#ifndef X70_MENU_DRIVER_H
#define X70_MENU_DRIVER_H

#include "x70_menu_types.h"
#include "x70_menu_driver_keys.h"

enum x70_menu_driver_status {
    X70_MENU_DRIVER_FAILED = -1,
    X70_MENU_DRIVER_DONE = 0,
    X70_MENU_DRIVER_WAITING = 1,
};

/* The occurrence of `node` in `parent` an ancestor of the target opens from:
 * a node shared by several rows is entered through this row's key. */
struct x70_menu_driver_opening {
    const struct x70_menu_node *parent, *node;
    unsigned int key;
};

/* A row of stock's menu: `parent`'s child `key`, opening `node` (0 for an
 * option or operation row). */
struct x70_menu_driver_target {
    const struct x70_menu_node *parent, *node;
    unsigned int key;
    const struct x70_menu_driver_opening *openings;
    unsigned int opening_count;
};

/* A switch between stock's menu roots through its category tabs. The route
 * is the body's (x70_menu_driver_root_route). */
struct x70_menu_driver_root_route;

/* Called (on the UI task, from stock's queue) when a key the driver awaits
 * has been processed. */
void x70_menu_driver_set_wake(void (*wake)(void));

/* One key press and release, sent once stock is ready for it: 0, or -1 when
 * stock refuses it or another key is held. A held key that stock refuses
 * when sent sets x70_menu_driver_failed and wakes the caller. */
int x70_menu_driver_send_key(enum x70_menu_driver_key key);
/* Whether stock takes a key now: no pending mode change, recording-parameter
 * request or playback operation (the readiness every driver key waits for). */
int x70_menu_driver_ready(void);
/* The camera's code of a driver key. */
unsigned int x70_menu_driver_key_code(enum x70_menu_driver_key key);
/* A key is held for stock, or sent and not processed yet. */
int x70_menu_driver_busy(void);
/* A key failed to reach stock; cleared by x70_menu_driver_reset. */
int x70_menu_driver_failed(void);
/* Whether stock's key event `code` (its press, or release) is one the
 * driver sent; each sent event is claimed once. */
int x70_menu_driver_claim_key(unsigned int code, int release);
/* Forget any key in flight and any root switch. */
void x70_menu_driver_reset(void);

/* Send `key` and await its processing, after which stock shows `expected`
 * (0: any node): WAITING, or FAILED when stock refuses the key. */
int x70_menu_driver_press(enum x70_menu_driver_key key, const struct x70_menu_node *expected);
/* The key last pressed: WAITING until processed, FAILED when it failed or
 * left stock elsewhere than expected, else DONE. */
int x70_menu_driver_pressed(void);

/* Resolve (`parent`, `key`, `child`) before synchronous cursor moves. `child`
 * is the native descriptor or the shared page this occurrence's registered
 * open_page owner presents. Never resolve by key alone. DONE there; FAILED
 * for another parent, missing/ambiguous occurrence or unselectable row,
 * without moving for an invalid target. */
int FM_menuDriverSelect(const struct x70_menu_node *parent, unsigned int key,
                           const struct x70_menu_node *child);
/* Descend from stock's cursor to the target's parent, one key per ancestor,
 * then select the row: DONE with the cursor on it. An ancestor shared by
 * several rows that latches its value is moved by a key (WAITING). */
int x70_menu_driver_open(const struct x70_menu_driver_target *target);
/* x70_menu_driver_open for a row the caller activates next. Where stock writes
 * a row's value to its setting on a cursor key, the row is entered with one
 * (WAITING), so the setting holds it as after the user's own key. */
int x70_menu_driver_open_activated(const struct x70_menu_driver_target *target);
/* Ascend to `node` and select row *row there: DONE when it is selected. A
 * category rail entered on the way updates *row to stock's own row. */
int x70_menu_driver_restore(const struct x70_menu_node *node, unsigned int *row);

/* Start switching stock's menu to `root`; 0, or -1 when no route exists. */
int x70_menu_driver_switch_root(const struct x70_menu_node *root);
/* The root a switch is moving to, or 0. */
const struct x70_menu_node *x70_menu_driver_switching_root(void);
/* Advance the switch: DONE when stock shows `root` with its cursor active. */
int x70_menu_driver_switch_step(void);

#endif
