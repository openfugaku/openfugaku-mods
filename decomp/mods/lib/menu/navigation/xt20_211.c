/* Native menu navigation on the X-T20 (lib/menu/navigation).
 *
 * Existing target bindings own the REC menu root and menu state ABI; all
 * routes follow live row keys. No cursor, saved setting, menu header or stock
 * checkpoint is written here. A step uses the command stock's own key handler
 * records (ui_exe_record 0x20) and the native dispatcher consumes, so the
 * menu moves exactly as it does for the key. This port does not open rows of
 * the SET UP tab: moving the tab rail there needs the native mode transition,
 * which is not implemented; such a route is refused. */
#include "xpp_menu_navigation.h"
#include "x70_menu.h"
#include "fm_elapsed.h"
#include <string.h>

extern char recmenu_image_table[], setup_table[];
extern volatile unsigned char ui_mode;
extern volatile unsigned char menu_open;
extern volatile unsigned short ui_c_rec_state;
extern volatile unsigned int menu_node[];
extern int dispatch_get_milliseconds(int *milliseconds);
extern int fn_record_menu_open(unsigned int key);
extern unsigned int ui_record_control_dispatch_candidate(void);
extern void ui_exe_record(unsigned int command, unsigned int operation,
                           unsigned int argument, unsigned int fourth, unsigned int fifth);
extern int xpp_menu_entries_key(unsigned int *code, unsigned int flags);

enum { ROUTE_ROWS = 128, ROUTE_STEPS = 64 };
volatile int xpp_menu_navigation_status;
static struct xpp_menu_route active_route;
static unsigned int route_level, route_steps, route_closing;
static const struct menu_table *expected_table;
static unsigned int expected_row;
static unsigned int expected_open, awaiting, sent_at, retry_at, retrying;
static unsigned int expected_state, expected_mode;
static int route_active;
static void (*route_shown)(void);         /* xpp_menu_open_shown's: no row to go to */
/* The menu on screen was opened by a route (see xpp_menu_route_owned). */
static int route_owned;
static int allowed_mode(void) { return ui_mode == 3u; }
static int native_ready(void) { return ui_mode == 5u || (ui_mode == 3u && ui_c_rec_state == 28u); }
static unsigned int command_queued, command_key;
static void route_step(void);
static void move_native(void);
static void open_native(void);

static const struct menu_table *tab_bar(void)
{
    return (const struct menu_table *)((const struct menu_table *)recmenu_image_table)->parent;
}

static unsigned int rows(const struct menu_table *table)
{
    unsigned int n;
    if (!table || !table->rows) return 0;
    for (n = 0; n < ROUTE_ROWS; ++n)
        if (table->rows[n].key == XPP_MENU_ROW_END) return n;
    return 0;
}

static int find(const struct menu_table *table, unsigned int key,
                 const struct menu_table *child, struct xpp_menu_route *route,
                 const struct menu_table **parents, unsigned int depth)
{
    unsigned int n, count = rows(table);
    if (depth == XPP_MENU_ROUTE_DEPTH) return 0;
    for (n = 0; n < depth; ++n) if (parents[n] == table) return 0;
    parents[depth] = table;
    for (n = 0; n < count; ++n) {
        const struct menu_table *next = (const struct menu_table *)table->rows[n].child;
        route->keys[depth] = table->rows[n].key;
        if ((key && table->rows[n].key == key) || (child && next == child)) {
            route->depth = depth + 1;
            route->icon = table->resources ? table->resources[n].words[1] : 0;
            if (route->icon >> 24 != 0xffu) route->icon = 0;
            return 1;
        }
        if (next && next->property == XPP_MENUCOM_PROPERTY &&
            find(next, key, child, route, parents, depth + 1)) return 1;
    }
    return 0;
}

int xpp_menu_find_route(unsigned int key, const struct menu_table *child,
                         struct xpp_menu_route *route)
{
    const struct menu_table *bar, *parents[XPP_MENU_ROUTE_DEPTH];
    struct xpp_menu_route candidate = {0};
    unsigned int tab, count;
    if (!route || (!key && !child) || !allowed_mode()) return 0;
    bar = tab_bar();
    count = rows(bar);
    for (tab = 0; tab < count; ++tab) {
        const struct menu_table *root = (const struct menu_table *)bar->rows[tab].child;
        if ((const void *)root == (const void *)setup_table) continue;
        if (find(root, key, child, &candidate, parents, 0)) {
            candidate.tab = tab;
            *route = candidate;
            return 1;
        }
    }
    return 0;
}

static void stop(int status)
{
    route_active = awaiting = 0;
    xpp_menu_navigation_status = status;
}

static int send(unsigned int key)
{
    int now;
    if (dispatch_get_milliseconds(&now)) { stop(-5); return 0; }
    if (!retrying) sent_at = (unsigned int)now;
    retry_at = (unsigned int)now;
    awaiting = 0;
    expected_table = (const struct menu_table *)menu_node[0];
    expected_row = menu_node[2];
    expected_open = menu_open;
    expected_state = ui_c_rec_state;
    expected_mode = ui_mode;
    if (command_queued) { stop(-16); return 0; }
    command_key = key;
    command_queued = 1;
    if (x70_menu_post(move_native)) { command_queued = 0; stop(-16); return 0; }
    return 1;
}

static void move_native(void)
{
    unsigned int key = command_key, release = key, operation, argument = 0, source = 0x25u;
    const struct menu_table *table = (const struct menu_table *)menu_node[0];
    int taken, final;
    command_queued = 0;
    if (!route_active || !menu_open || !table || !native_ready()) {
        stop(-5);
        return;
    }
    final = !route_closing && route_level > active_route.depth;
    /* The destination's activation may itself request another menu operation. */
    if (final) stop(0);
    /* Keep custom rows' activation/context and paired-release policy in the
     * menu engine. Stock rows use the command emitted by native key handlers;
     * no scanner key or cursor field is synthesized. */
    taken = xpp_menu_entries_key(&key, 0);
    if (!taken) {
        if (final) { route_active = 1; xpp_menu_navigation_status = 1; }
        switch (key) {
        case 2: operation = 5u; source = 1u; break;
        case 3: operation = 4u; source = 1u; break;
        case 4: operation = 0x17u; argument = table->index & 0xffu; break;
        case 5: operation = 0x16u; argument = table->index & 0xffu; break;
        case 9:
            if (table->property != XPP_MENUCOM_PROPERTY && table->parent) {
                operation = 0x17u;
                argument = ((const struct menu_table *)table->parent)->index & 0xffu;
                source = 0x22u;
            } else { operation = 2u; argument = table->index & 0xffu; }
            break;
        default:
            (void)xpp_menu_entries_key(&release, 0x800u);
            stop(-95);
            return;
        }
        ui_exe_record(0x20u, operation, argument, source, 0);
        (void)ui_record_control_dispatch_candidate();
    }
    (void)xpp_menu_entries_key(&release, 0x800u);
    if ((!final || !taken) && x70_menu_post(route_step)) stop(-16);
}

static void route_step(void)
{
    const struct menu_table *current = (const struct menu_table *)menu_node[0];
    const struct menu_table *bar = tab_bar();
    unsigned int row = menu_node[2], target;
    if (!route_active) return;
    if (!allowed_mode() || ++route_steps > ROUTE_STEPS) { stop(-5); return; }
    if (route_closing && !menu_open) { stop(0); return; }
    if (!route_closing && route_level > active_route.depth) {
        if (current != expected_table || menu_open != expected_open) { stop(0); return; }
        if (retrying) (void)send(5);
        else {
            expected_state = ui_c_rec_state;
            expected_mode = ui_mode;
            awaiting = 1;
        }
        return;
    }
    /* Resume from later UI events while native menu construction is pending.
     * menu_open is published before the recording UI reaches its menu state.
     * Native command0x20 navigation belongs to that settled state28. */
    if (menu_open && !native_ready()) {
        expected_table = current;
        expected_row = row;
        expected_open = menu_open;
        expected_state = ui_c_rec_state;
        expected_mode = ui_mode;
        awaiting = 1;
        return;
    }
    if (!route_closing && !active_route.depth) {
        void (*const shown)(void) = route_shown;
        if (!menu_open) { awaiting = 1; return; }
        stop(0);
        if (shown) shown();
        return;
    }
    if (current == expected_table && row == expected_row && menu_open == expected_open &&
        ui_c_rec_state == expected_state && ui_mode == expected_mode && !retrying) {
        awaiting = 1;
        return;
    }
    if (route_closing) {
        (void)send(9);
        return;
    }
    if (!menu_open) { stop(-5); return; }
    /* First return to the native tab rail, including when MENU reopened a
     * remembered sub-list. LEFT uses stock's parent stack. */
    if (route_level == 0) {
        if (current != bar) {
            (void)send(current->property == XPP_MENUCOM_PROPERTY ? 4 : 9);
            return;
        }
        if (row != active_route.tab) { (void)send(row > active_route.tab ? 2 : 3); return; }
        route_level = 1;
        (void)send(5);
        return;
    }
    for (target = 0; target < rows(current); ++target)
        if (current->rows[target].key == active_route.keys[route_level - 1]) break;
    if (target == rows(current)) { stop(-2); return; }
    if (row != target) { (void)send(row > target ? 2 : 3); return; }
    ++route_level;
    (void)send(5);
}

/* Called at the stock UI transport boundary. No extra event, cursor write or
 * busy loop is needed while the native menu transition is in flight. */
void xpp_menu_navigation_event(void)
{
    int now;
    if (!route_active || !awaiting) return;
    if (!allowed_mode() || dispatch_get_milliseconds(&now)) { stop(-5); return; }
    if (menu_open != expected_open || (const struct menu_table *)menu_node[0] != expected_table ||
        menu_node[2] != expected_row || ui_c_rec_state != expected_state || ui_mode != expected_mode) {
        sent_at = (unsigned int)now;
        awaiting = 0;
        route_step();
    } else if (FM_Elapsed_waited((unsigned int)now, sent_at, 1000u)) stop(-5);
    else if (menu_open && native_ready() && FM_Elapsed_waited((unsigned int)now, retry_at, 100u)) {
        /* Native guards may decline a command while the first menu frame is
         * being built. Retry from the live cursor without extending the
         * one-second stall deadline or the overall operation bound. */
        awaiting = 0;
        retrying = 1;
        route_step();
        retrying = 0;
    }
}

static void open_native(void)
{
    int now;
    command_queued = 0;
    if (!route_active || ui_mode != 3u || menu_open ||
        !x70_menu_rec_without_active_menu() || dispatch_get_milliseconds(&now)) {
        stop(-5);
        return;
    }
    sent_at = retry_at = (unsigned int)now;
    expected_table = (const struct menu_table *)menu_node[0];
    expected_row = menu_node[2];
    expected_open = menu_open;
    expected_state = ui_c_rec_state;
    expected_mode = ui_mode;
    /* Run on a posted UI event, after the app's input callback. The opener
     * records command0x20; its native dispatcher executes that command before
     * the next UI iteration clears the current-command record. No key event
     * carries this open, so a front end that draws the menu for the MENU key
     * learns about it through xpp_menu_route_owned(). */
    route_owned = 1;
    (void)fn_record_menu_open(((const struct menu_table *)recmenu_image_table)->index);
    (void)ui_record_control_dispatch_candidate();
    awaiting = 1;
}

static int open_route(const struct xpp_menu_route *route)
{
    if (!allowed_mode() || route_active || command_queued || xpp_menu_post_pending(route_step) ||
        (!menu_open && !x70_menu_rec_without_active_menu())) return -16;
    active_route = *route;
    route_level = route_steps = route_closing = 0;
    route_active = 1;
    expected_table = 0;
    expected_row = ~0u;
    xpp_menu_navigation_status = 1;
    if (menu_open) { route_step(); return xpp_menu_navigation_status < 0 ? -5 : 0; }
    awaiting = 0;
    command_queued = 1;
    if (x70_menu_post(open_native)) { command_queued = 0; stop(-16); return -16; }
    return 0;
}

int xpp_menu_open_route(const struct xpp_menu_route *route)
{
    if (!route || !route->depth || route->depth > XPP_MENU_ROUTE_DEPTH) return -16;
    return open_route(route);
}

int xpp_menu_open_shown(void (*shown)(void))
{
    static const struct xpp_menu_route none;
    if (menu_open) return -16;
    const int answer = open_route(&none);
    if (!answer) route_shown = shown;
    return answer;
}

int xpp_menu_close_native(void)
{
    if (route_active || command_queued || xpp_menu_post_pending(route_step) || !allowed_mode()) return -16;
    if (!menu_open) return 0;
    route_steps = route_level = 0;
    route_closing = route_active = 1;
    xpp_menu_navigation_status = 1;
    return send(9) ? 0 : -16;
}

/* xpp_menu_navigation.h: whether the menu on screen is the one a route opened
 * (its opener records the MENU command, so no MENU key reached a front end).
 * A front end takes that menu over as it does for the MENU key; the answer
 * clears once stock's menu has closed. UI task only. */
int xpp_menu_route_owned(void)
{
    if (route_owned && !menu_open && !route_active && !command_queued) route_owned = 0;
    return route_owned;
}

/* xpp_menu_navigation.h: whether a route is still moving the menu's cursors
 * (from its target row on, stock holds the position the route left). */
int xpp_menu_route_running(void)
{
    return route_active != 0;
}
