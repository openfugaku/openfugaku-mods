/* Stock's menu driven to a row, back to a neutral row and between roots,
 * one processed key at a time (include/x70_menu_driver.h). */
#include "x70_menu.h"
#include "x70_screen_overlay.h"
#include "driver_body.h"

#define DRIVER_DEPTH_LIMIT 10u
#define DRIVER_ROW_LIMIT 1000u
#define DRIVER_RAIL_MOVES 20u

#define DRIVER_READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define DRIVER_WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))

static void (*driver_wake)(void);
/* The key in flight: set when sent, cleared once stock's scene queue has run
 * after its menu queue processed it; the node stock shows then. Tools read
 * these words and driver_root_route (the root switch in progress). */
static X70_SHARED volatile unsigned int driver_key_pending, driver_key_failed;
static const struct x70_menu_node *driver_key_expected;
/* A key held until stock is ready (the key plus one), whether its processing
 * is awaited, and whether a readiness check is queued on the UI task. */
static X70_SHARED volatile unsigned int driver_key_held;
static unsigned int driver_held_awaited, driver_ready_queued;
static unsigned int rail_entering;
/* The row (plus one) x70_menu_driver_open_activated's key was sent to reach. */
static unsigned int driver_row_keyed;

enum root_switch_step { ROOT_ASCEND, ROOT_RAIL, ROOT_ENTER };
static const struct x70_menu_driver_root_route *driver_root_route;
static enum root_switch_step driver_root_step;
static unsigned int driver_root_moves, driver_root_menu_requested;
/* Each press and release sent, until the key filter claims it on arrival
 * (x70_menu_driver_claim_key); a reset keeps them, as stock still gets
 * them. The oldest is overwritten when all are taken. */
#define DRIVER_SENT_LIMIT 8u
static volatile unsigned int driver_sent[DRIVER_SENT_LIMIT];
static unsigned int driver_sent_next;

void x70_menu_driver_set_wake(void (*wake)(void)) { driver_wake = wake; }

static void wake(void)
{
    if (driver_wake) driver_wake();
}

unsigned int x70_menu_driver_key_code(enum x70_menu_driver_key key)
{
    return x70_menu_driver_body_key(key);
}

static void key_processed(void)
{
    if (!DRIVER_READ(driver_key_pending)) return;
    DRIVER_WRITE(driver_key_pending, 0);
    wake();
}

/* Stock's menu queue has taken the key; its scene work follows on the
 * screen-overlay queue, after which the cursor and scene have settled. */
static void key_dispatched(void)
{
    if (!DRIVER_READ(driver_key_pending)) return;
    if (x70_screen_overlay_post(key_processed)) {
        DRIVER_WRITE(driver_key_failed, 1);
        DRIVER_WRITE(driver_key_pending, 0);
        wake();
    }
}

static int send_event(unsigned int code, int release)
{
    unsigned int slot = driver_sent_next++ % DRIVER_SENT_LIMIT;
    DRIVER_WRITE(driver_sent[slot], code << 1 | (release != 0));
    if (!x70_menu_driver_body_send(code, release)) return 0;
    DRIVER_WRITE(driver_sent[slot], 0);
    return -1;
}

int x70_menu_driver_claim_key(unsigned int code, int release)
{
    unsigned int event = code << 1 | (release != 0), i;
    for (i = 0; i < DRIVER_SENT_LIMIT; i++) {
        if (DRIVER_READ(driver_sent[i]) != event) continue;
        DRIVER_WRITE(driver_sent[i], 0);
        return 1;
    }
    return 0;
}

/* Queue `key` to stock, then, when awaited, the barrier its processing ends
 * at: 0, or -1 refused. */
static int transmit(enum x70_menu_driver_key key, unsigned int awaited)
{
    unsigned int code = x70_menu_driver_body_key(key);
    if (!code || send_event(code, 0) || send_event(code, 1))
        return -1;
    return awaited && x70_menu_post(key_dispatched) ? -1 : 0;
}

static void held_failed(void)
{
    DRIVER_WRITE(driver_key_held, 0);
    DRIVER_WRITE(driver_key_failed, 1);
    DRIVER_WRITE(driver_key_pending, 0);
    wake();
}

/* Runs on the UI task until stock is ready for the held key, then sends it.
 * Each check follows the work stock queued meanwhile. */
static void send_held(void)
{
    unsigned int held = DRIVER_READ(driver_key_held);
    if (held && !x70_menu_driver_body_ready()) {
        x70_menu_driver_body_yield();
        if (x70_menu_post(send_held)) {
            driver_ready_queued = 0;
            held_failed();
        }
        return;
    }
    driver_ready_queued = 0;
    if (!held) return;
    DRIVER_WRITE(driver_key_held, 0);
    if (transmit((enum x70_menu_driver_key)(held - 1u), driver_held_awaited)) held_failed();
    else if (!driver_held_awaited) wake();
}

/* Send `key` once stock is ready for it: now, or held until then. */
static int send(enum x70_menu_driver_key key, unsigned int awaited)
{
    if (DRIVER_READ(driver_key_held) || !x70_menu_driver_body_key(key)) return -1;
    if (x70_menu_driver_body_ready()) return transmit(key, awaited);
    driver_held_awaited = awaited;
    DRIVER_WRITE(driver_key_held, key + 1u);
    if (driver_ready_queued) return 0;
    if (x70_menu_post(send_held)) {
        DRIVER_WRITE(driver_key_held, 0);
        return -1;
    }
    driver_ready_queued = 1;
    return 0;
}

int x70_menu_driver_send_key(enum x70_menu_driver_key key) { return send(key, 0); }

int x70_menu_driver_ready(void) { return x70_menu_driver_body_ready(); }

/* Send `key`, awaiting its processing with stock at `expected` (0: any). */
static int send_awaited(enum x70_menu_driver_key key, const struct x70_menu_node *expected)
{
    driver_key_expected = expected;
    DRIVER_WRITE(driver_key_pending, 1);
    if (send(key, 1)) {
        DRIVER_WRITE(driver_key_pending, 0);
        return X70_MENU_DRIVER_FAILED;
    }
    return X70_MENU_DRIVER_WAITING;
}

/* WAITING while a key is in flight, FAILED when it failed or left stock
 * elsewhere than expected, DONE when the driver may continue. */
static int key_settled(void)
{
    if (DRIVER_READ(driver_key_failed)) return X70_MENU_DRIVER_FAILED;
    if (DRIVER_READ(driver_key_pending)) return X70_MENU_DRIVER_WAITING;
    if (driver_key_expected && x70_menu_driver_body_node() != driver_key_expected)
        return X70_MENU_DRIVER_FAILED;
    return X70_MENU_DRIVER_DONE;
}

int x70_menu_driver_press(enum x70_menu_driver_key key, const struct x70_menu_node *expected)
{
    return send_awaited(key, expected);
}

int x70_menu_driver_pressed(void) { return key_settled(); }

int x70_menu_driver_busy(void)
{
    return DRIVER_READ(driver_key_pending) || DRIVER_READ(driver_key_held);
}

int x70_menu_driver_failed(void) { return DRIVER_READ(driver_key_failed) != 0; }

void x70_menu_driver_reset(void)
{
    driver_key_expected = 0;
    DRIVER_WRITE(driver_key_held, 0);
    DRIVER_WRITE(driver_key_pending, 0);
    DRIVER_WRITE(driver_key_failed, 0);
    rail_entering = driver_row_keyed = 0;
    driver_root_route = 0;
    driver_root_step = ROOT_ASCEND;
    driver_root_moves = driver_root_menu_requested = 0;
}

static int table_end(const struct x70_menu_node *node, unsigned int raw)
{
    return node->children_18[raw].key == (int)X70_MENU_CHILD_END_KEY &&
        !node->children_18[raw].node;
}

int FM_menuDriverSelect(const struct x70_menu_node *parent, unsigned int key,
                           const struct x70_menu_node *child)
{
    const struct x70_menu_node *node = x70_menu_driver_body_node();
    unsigned int raw, count, target = DRIVER_ROW_LIMIT, steps;
    int status;
    if (!node || !node->children_18 || node != parent) return X70_MENU_DRIVER_FAILED;
    /* A presented open_page row names its shared page, not the private
     * descriptor stock selects. Resolve only through this occurrence's
     * registered owner; a key alone cannot identify a duplicate row. */
    for (raw = 0; raw < DRIVER_ROW_LIMIT && !table_end(node, raw); ++raw) {
        const struct x70_menu_item *owner;
        if ((unsigned int)node->children_18[raw].key != key) continue;
        if (node->children_18[raw].node != child) {
            owner = x70_menu_row_item(node, raw);
            if (!child || !owner || !owner->open_page ||
                x70_menu_item_node(owner) != child) continue;
        }
        if (target != DRIVER_ROW_LIMIT) return X70_MENU_DRIVER_FAILED;
        target = raw;
    }
    count = raw;
    if (count == DRIVER_ROW_LIMIT || target == DRIVER_ROW_LIMIT)
        return X70_MENU_DRIVER_FAILED;
    status = x70_menu_driver_body_row_status(target);
    if (status < 0 || status > 1) return X70_MENU_DRIVER_FAILED;
    /* No dispatch for an absent, ambiguous or unselectable occurrence.
     * A full traversal is enough even if stock refuses to advance. */
    for (steps = 0; steps < count; ++steps) {
        unsigned int row = x70_menu_driver_body_row();
        if (row >= count || x70_menu_driver_body_node() != parent)
            return X70_MENU_DRIVER_FAILED;
        if (row == target) {
            status = x70_menu_driver_body_row_status(row);
            return status >= 0 && status < 2 ? X70_MENU_DRIVER_DONE : X70_MENU_DRIVER_FAILED;
        }
        if (steps + 1 == count || !x70_menu_driver_body_step(node))
            return X70_MENU_DRIVER_FAILED;
    }
    return X70_MENU_DRIVER_FAILED;
}

/* Select the row of stock's node that opens `child`: the target's recorded
 * opening when it names one there, else the first such row. */
static int select_child(const struct x70_menu_driver_target *target,
                        const struct x70_menu_node *child)
{
    const struct x70_menu_node *node = x70_menu_driver_body_node();
    unsigned int i, steps;
    for (i = 0; i < target->opening_count; ++i) {
        const struct x70_menu_driver_opening *opening = &target->openings[i];
        unsigned int matches = 0, raw, row;
        if (opening->node != child || opening->parent != node) continue;
        for (raw = 0; raw < DRIVER_ROW_LIMIT && !table_end(node, raw); ++raw)
            if (node->children_18[raw].node == child) ++matches;
        /* A shared-node chooser also latches its selected value in stock's
         * controller; its real key updates both cursor and value. */
        row = x70_menu_driver_body_row();
        if (matches > 1 && (unsigned int)node->children_18[row].key != opening->key)
            return send_awaited(X70_MENU_DRIVER_DOWN, node);
        return FM_menuDriverSelect(node, opening->key, child);
    }
    for (steps = 0; steps < DRIVER_ROW_LIMIT; ++steps) {
        unsigned int row = x70_menu_driver_body_row();
        if (row >= DRIVER_ROW_LIMIT || !node || !node->children_18)
            return X70_MENU_DRIVER_FAILED;
        if (node->children_18[row].node == child)
            return x70_menu_driver_body_row_status(row) < 2 ?
                X70_MENU_DRIVER_DONE : X70_MENU_DRIVER_FAILED;
        if (!x70_menu_driver_body_step(node)) return X70_MENU_DRIVER_FAILED;
    }
    return X70_MENU_DRIVER_FAILED;
}

/* Each ancestor runs its scene transition before the next key: cursor-only
 * descent leaves a root controller behind its child screen's cursor, so the
 * final key would reach the wrong screen. */
int x70_menu_driver_open(const struct x70_menu_driver_target *target)
{
    const struct x70_menu_node *node, *current;
    unsigned int depth = 0;
    int status = key_settled();
    if (status) return status;
    current = x70_menu_driver_body_node();
    if (!target || !target->parent) return X70_MENU_DRIVER_FAILED;
    if (current != target->parent) {
        for (node = target->parent; node && node->parent_14 != current; node = node->parent_14)
            if (++depth >= DRIVER_DEPTH_LIMIT) return X70_MENU_DRIVER_FAILED;
        if (!node || x70_menu_driver_body_depth() + depth + 1u >= DRIVER_DEPTH_LIMIT)
            return X70_MENU_DRIVER_FAILED;
        status = select_child(target, node);
        if (status) return status;
        return send_awaited(X70_MENU_DRIVER_DESCEND, node);
    }
    driver_key_expected = 0;
    return FM_menuDriverSelect(target->parent, target->key, target->node);
}

/* Stock's activation of a list such as RESIZE's sizes reads the setting its
 * cursor keys write, not the cursor. Step back to the row before the target
 * and enter the target with one real key: stock writes this row's value and
 * no other. */
int x70_menu_driver_open_activated(const struct x70_menu_driver_target *target)
{
    const struct x70_menu_node *node;
    unsigned int count, row, before;
    int status;
    if (driver_row_keyed) {
        row = driver_row_keyed - 1u;
        status = key_settled();
        if (status == X70_MENU_DRIVER_WAITING) return status;
        driver_row_keyed = 0;
        return status || x70_menu_driver_body_row() != row ? X70_MENU_DRIVER_FAILED : X70_MENU_DRIVER_DONE;
    }
    status = x70_menu_driver_open(target);
    if (status) return status;
    node = x70_menu_driver_body_node();
    row = x70_menu_driver_body_row();
    if (!x70_menu_driver_body_key_writes(node, row)) return X70_MENU_DRIVER_DONE;
    for (count = 0; !table_end(node, count); ++count) {}
    for (before = row; (before = (before ? before : count) - 1u) != row;) {
        status = x70_menu_driver_body_row_status(before);
        if (status >= 0 && status < 2) break;
    }
    /* The only row that can be chosen: no key moves onto it. */
    if (before == row) return X70_MENU_DRIVER_DONE;
    status = FM_menuDriverSelect(node, (unsigned int)node->children_18[before].key,
                                 node->children_18[before].node);
    if (status) return status;
    driver_row_keyed = row + 1u;
    return send_awaited(X70_MENU_DRIVER_DOWN, node);
}

int x70_menu_driver_restore(const struct x70_menu_node *neutral, unsigned int *row)
{
    const struct x70_menu_node *node, *ancestor;
    unsigned int steps;
    int status = key_settled();
    if (status) return status;
    node = x70_menu_driver_body_node();
    if (!x70_menu_driver_body_active()) return X70_MENU_DRIVER_FAILED;
    /* The category rail: enter the neutral root, whose row stock restores. */
    if (x70_menu_driver_body_depth() == 1u && node->children_18 &&
        node->children_18[x70_menu_driver_body_row()].node == neutral) {
        rail_entering = 1;
        return send_awaited(X70_MENU_DRIVER_DESCEND, neutral);
    }
    if (rail_entering && node == neutral) {
        *row = x70_menu_driver_body_row();
        rail_entering = 0;
    }
    if (node != neutral) {
        for (steps = 0, ancestor = node; ancestor && ancestor != neutral;
             ancestor = ancestor->parent_14)
            if (++steps >= DRIVER_DEPTH_LIMIT) return X70_MENU_DRIVER_FAILED;
        if (!ancestor) return X70_MENU_DRIVER_FAILED;
        return send_awaited(X70_MENU_DRIVER_ASCEND, node->parent_14);
    }
    driver_key_expected = 0;
    for (steps = 0; x70_menu_driver_body_row() != *row && steps < DRIVER_ROW_LIMIT; ++steps)
        if (!x70_menu_driver_body_step(neutral)) return X70_MENU_DRIVER_FAILED;
    return x70_menu_driver_body_node() == neutral && x70_menu_driver_body_row() == *row ?
        X70_MENU_DRIVER_DONE : X70_MENU_DRIVER_FAILED;
}

int x70_menu_driver_switch_root(const struct x70_menu_node *root)
{
    const struct x70_menu_driver_root_route *route = x70_menu_driver_body_route(root);
    x70_menu_driver_reset();
    if (!route) return -1;
    driver_root_route = route;
    return 0;
}

const struct x70_menu_node *x70_menu_driver_switching_root(void)
{
    return driver_root_route ? driver_root_route->root : 0;
}

static int root_failed(void)
{
    x70_menu_driver_reset();
    return X70_MENU_DRIVER_FAILED;
}

int x70_menu_driver_switch_step(void)
{
    const struct x70_menu_driver_root_route *route = driver_root_route;
    const struct x70_menu_node *rail;
    int status;
    if (!route) return X70_MENU_DRIVER_FAILED;
    rail = route->root->parent_14;
    if (DRIVER_READ(driver_key_failed)) return root_failed();
    if (DRIVER_READ(driver_key_pending)) return X70_MENU_DRIVER_WAITING;
    driver_key_expected = 0;
    /* Stock shows the root: after the key that enters it from the rail, or
     * after CONFIRM reopened a menu that settled without one, which stock
     * opens at the root itself rather than on the rail. */
    if (driver_root_step != ROOT_ASCEND &&
        x70_menu_driver_body_context() == route->context &&
        x70_menu_driver_body_node() == route->root && x70_menu_driver_body_active()) {
        x70_menu_driver_reset();
        return X70_MENU_DRIVER_DONE;
    }
    if (driver_root_step == ROOT_ENTER) return X70_MENU_DRIVER_WAITING;
    if (driver_root_step == ROOT_ASCEND) {
        driver_root_step = ROOT_RAIL;
        return send_awaited(X70_MENU_DRIVER_ASCEND, 0) < 0 ?
            root_failed() : X70_MENU_DRIVER_WAITING;
    }
    /* Crossing menu contexts deactivates the cursor after the key; the
     * caller's scene observer wakes this step when the new menu is in. */
    if (!x70_menu_driver_body_active()) return X70_MENU_DRIVER_WAITING;
    if (x70_menu_driver_body_node() != rail) {
        const struct x70_menu_node *node = x70_menu_driver_body_node();
        unsigned int depth = 0;
        /* Stock was below a root (a page inside it): each ASCEND climbs one
         * level, so climb again until the rail. */
        while (node && node != rail && ++depth < DRIVER_DEPTH_LIMIT) node = node->parent_14;
        if (node != rail) return X70_MENU_DRIVER_WAITING;
        if (driver_root_moves >= DRIVER_RAIL_MOVES || send_awaited(X70_MENU_DRIVER_ASCEND, 0) < 0)
            return root_failed();
        ++driver_root_moves;
        return X70_MENU_DRIVER_WAITING;
    }
    status = x70_menu_driver_body_rail_settling(route);
    if (status == 2 && !driver_root_menu_requested) {
        driver_root_menu_requested = 1;
        return send_awaited(X70_MENU_DRIVER_CONFIRM, 0) < 0 ?
            root_failed() : X70_MENU_DRIVER_WAITING;
    }
    if (status) return X70_MENU_DRIVER_WAITING;
    if (x70_menu_driver_body_context() == route->context &&
        x70_menu_driver_body_row() == route->tab_row) {
        driver_root_step = ROOT_ENTER;
        return send_awaited(X70_MENU_DRIVER_DESCEND, 0) < 0 ?
            root_failed() : X70_MENU_DRIVER_WAITING;
    }
    if (driver_root_moves >= DRIVER_RAIL_MOVES || send_awaited(route->direction, 0) < 0)
        return root_failed();
    ++driver_root_moves;
    return X70_MENU_DRIVER_WAITING;
}
