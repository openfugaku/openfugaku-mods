#include "tap_navigation.h"
#include "root_menu.h"
#include "scene_cover.h"
#include "mode_switch.h"
#include "iq_provider.h"
#include "../input_profile.h"
#include "fm_xpp_menu_rows.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "x70_lifetime.h"
#include "xpp_stock_entry.h"
#include "x70_menu.h"
#include "xpp_menu_lists.h"
#include "xpp_menu_cursor.h"
#include "xpp_menu_entries.h"
#if XPP_FOCAL_HAS_MY_MENU
#include "xpp_menu_my_menu.h"
#endif
#include "xt20_crumbs.h"
#include <string.h>

extern volatile unsigned char ui_mode, ui_mode_pending, menu_open;
extern volatile unsigned short osd_current_screen;
extern volatile unsigned int xpp_menu_injected_keys;
extern unsigned int FM_XppFocal_menuTab(void);
extern unsigned int FM_XppFocal_menuFocus(void);
extern void FM_XppFocal_menuSelectTab(unsigned int tab);
extern int FM_XppFocal_menuFocusRow(unsigned int row);
extern int FM_XppFocal_menuTopLevel(void);
extern int FM_XppFocal_menuRailFocused(void);
extern int FM_XppFocal_menuSectionActive(void);
extern int FM_XppFocal_menuSectionFocus(unsigned int visible);
extern unsigned int FM_XppFocal_menuSectionNext(unsigned int tab, unsigned int visible,
                                                  const void *table, unsigned int key, int *last);
extern int FM_XppFocal_qTable(const void *table, unsigned int key);
extern int FM_XppFocal_qEditGridTable(const void *table, unsigned int key);
extern unsigned int xpp_menu_current_visible_row_count(void);
extern unsigned int xpp_menu_current_visible_cursor(void);
extern unsigned int xpp_menu_current_raw_row_count(void);
extern unsigned int xpp_menu_current_visible_row(unsigned int visible_row);
extern int xpp_menu_current_row_selectable(unsigned int raw_row);
extern int xpp_menu_post_key(unsigned int code);
extern int xpp_menu_post_checked_key(unsigned int code, int (*check)(void));
/* The tone-curve mod's Q entry (weak: a card without it has no such tile). */
extern const struct xpp_menu_entry FM_ToneCurve_quick __attribute__((weak));
extern unsigned int FM_XppFocal_menuTabCount(void);
extern int FM_XppFocal_menuTabOfListRow(const void *list, unsigned int row);
extern int FM_XppFocal_menu_is_tab(const void *table, unsigned int tab);
extern int FM_XppFocal_menuOwnOption(void);

enum {
    XPP_FOCAL_TAP_MAX_STEPS = 80,
    XPP_FOCAL_TAP_MAX_RETRIES = 8,
    XPP_FOCAL_TAP_TIMEOUT_MS = 6000,
    XPP_FOCAL_TAP_TAB_SETTLE_MS = 80,
    XPP_FOCAL_TAP_OPTION_SETTLE_MS = 100,
    XPP_FOCAL_TAP_MODE_SETTLE_MS = 120,
    XPP_FOCAL_TAP_RETRY_MS = 250,
    XPP_FOCAL_TAP_MODE_POLL_MS = 100,
    XPP_FOCAL_TAP_INFLIGHT_MS = 500,
};
struct FM_XppFocalTapProbe {
    unsigned int requests, completed, canceled, timed_out, keys_posted, retries;
    unsigned int last_kind, last_target;
};
volatile struct FM_XppFocalTapProbe FM_XppFocal_tapProbe;

struct xpp_focal_tap_nav xpp_focal_tap;
static unsigned int xpp_focal_tap_reveal_pending;
unsigned int xpp_focal_seen_injected_keys;
unsigned int xpp_focal_drop_injected_code;
static struct x70_timer xpp_focal_tap_timer;
static volatile unsigned int xpp_focal_tap_timer_armed;

static void xpp_focal_tap_timer_fire__crumbed(void)
{
    __atomic_store_n(&xpp_focal_tap_timer_armed, 0u, __ATOMIC_RELEASE);
    FM_FocalHost_schedule();
}
static void xpp_focal_tap_timer_fire(void)
{
    xt20_crumb(4u, 0u); xpp_focal_tap_timer_fire__crumbed(); xt20_crumb(4u, 1u);
}
XPP_STOCK_CALLBACK(xpp_focal_tap_timer_fire);

void xpp_focal_tap_arm(unsigned int ms)
{
    if (__atomic_exchange_n(&xpp_focal_tap_timer_armed, 1u, __ATOMIC_ACQ_REL)) return;
    if (x70_timer_start(&xpp_focal_tap_timer, X70_TIMER_ONESHOT, ms ? ms : 1u, xpp_focal_tap_timer_fire))
        __atomic_store_n(&xpp_focal_tap_timer_armed, 0u, __ATOMIC_RELEASE);
}

void xpp_focal_tap_disarm(void)
{
    if (__atomic_exchange_n(&xpp_focal_tap_timer_armed, 0u, __ATOMIC_ACQ_REL))
        x70_timer_stop(&xpp_focal_tap_timer);
}

void xpp_focal_tap_reset(void)
{
    xpp_focal_steer_pending = 0;
    xpp_focal_tap_disarm();
    memset(&xpp_focal_tap, 0, sizeof xpp_focal_tap);
    xpp_focal_tap_reveal_pending = 0;
    xpp_focal_drop_injected_code = 0;
}

int xpp_focal_tap_holds_page(void)
{
    return xpp_focal_tap.kind == XPP_FOCAL_TAP_REFUSED ||
        (xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN &&
         (!xpp_focal_tap.ok_sent || xpp_focal_tap.entering || !xpp_focal_tap.press_seen));
}

static void xpp_focal_tap_finish(int ok)
{
    xpp_focal_tap_disarm();
    if (ok) ++FM_XppFocal_tapProbe.completed;
    memset(&xpp_focal_tap, 0, sizeof xpp_focal_tap);
}

int xpp_focal_walk_refused(unsigned int kind, unsigned int tab)
{
    return FM_XppFocal_walkRefused(kind == XPP_FOCAL_TAP_OPEN,
        FM_XppMenu_tabKey(tab) == XPP_FOCAL_SETUP_TAB_KEY, ui_mode);
}

static unsigned int xpp_focal_tab_mode(unsigned int tab)
{
    return FM_XppMenu_tabKey(tab) == XPP_FOCAL_SETUP_TAB_KEY ? XPP_UI_MODE_SETUP_REC : XPP_UI_MODE_REC;
}

static void xpp_focal_tap_parked(void)
{
    const unsigned int tab = xpp_focal_tap.target;
    const unsigned int mode = xpp_focal_tab_mode(tab);
    if (ui_mode != mode) {
        xpp_focal_tap_arm(XPP_FOCAL_TAP_MODE_POLL_MS);
        return;
    }
    const unsigned int row = xpp_focal_tap.open_on_focus;
    xpp_focal_tap_finish(1);
    /* Opacity follows the native mode even if parking left focus unchanged. */
    FM_FocalHost_redraw();
    if (row && FM_XppFocal_menuTopLevel() && !FM_XppFocal_menuRailFocused() &&
        FM_XppFocal_menuTab() == tab && FM_XppFocal_menuFocus() + 1u == row)
        xpp_focal_own_activate();
    else
        xpp_focal_menu_stock_arrived();
}

void xpp_focal_tap_cancel(int drop_unseen)
{
    xpp_focal_tap_disarm();
    int refused = xpp_focal_tap_holds_page();
    if (xpp_focal_tap.kind != XPP_FOCAL_TAP_NONE && xpp_focal_tap.kind != XPP_FOCAL_TAP_REFUSED)
        ++FM_XppFocal_tapProbe.canceled;
    if (drop_unseen && xpp_focal_tap.kind != XPP_FOCAL_TAP_OPEN &&
        xpp_focal_tap.in_flight && !xpp_focal_tap.press_seen)
        xpp_focal_drop_injected_code = xpp_focal_tap.sent_code;
    memset(&xpp_focal_tap, 0, sizeof xpp_focal_tap);
    if (refused) xpp_focal_tap.kind = XPP_FOCAL_TAP_REFUSED;
    xpp_focal_tap_reveal_pending = 0;
}

static int xpp_focal_clamp_dial(int steps)
{
    if (steps > 8) return 8;
    if (steps < -8) return -8;
    return steps;
}

void xpp_focal_tap_start(unsigned int kind, unsigned int target)
{
    unsigned int keep_flight = xpp_focal_tap.in_flight && !xpp_focal_tap.release_seen;
    unsigned int sent_code = xpp_focal_tap.sent_code;
    unsigned int press_seen = xpp_focal_tap.press_seen;
    unsigned int sent_ms = xpp_focal_tap.sent_ms;
    const void *sent_table = xpp_focal_tap.sent_table;
    unsigned int sent_key = xpp_focal_tap.sent_key;
    unsigned int sent_row = xpp_focal_tap.sent_row;
    int q_tap = kind == XPP_FOCAL_TAP_Q_TILE || kind == XPP_FOCAL_TAP_Q_DIAL;
    int qedit_tap = kind == XPP_FOCAL_TAP_QEDIT_SLOT ||
        (xpp_focal_qedit_mode && (kind == XPP_FOCAL_TAP_OPTION || kind == XPP_FOCAL_TAP_BACK));
    /* Stock's menu may be switching UI mode (SET-UP): the step waits for it. */
    if (!xpp_focal_open || !xpp_focal_stock_seen || xpp_focal_hidden)
        return;
    if (q_tap ? !xpp_focal_q_mode : xpp_focal_q_mode) return;
    if (kind == XPP_FOCAL_TAP_QEDIT_SLOT && xpp_focal_qedit_mode != 1u) return;
    if (xpp_focal_qedit_mode && !qedit_tap) return;
    xpp_focal_tap_disarm();
    xpp_focal_drop_injected_code = 0;
    memset(&xpp_focal_tap, 0, sizeof xpp_focal_tap);
    xpp_focal_tap.kind = kind;
    xpp_focal_tap.target = target;
    xpp_focal_tap.origin_table = menu_node.table;
    xpp_focal_tap.origin_key = menu_node.key;
    xpp_focal_tap.started_ms = FM_FocalHost_timestampMs();
    if (keep_flight) {
        xpp_focal_tap.in_flight = 1;
        xpp_focal_tap.sent_code = sent_code;
        xpp_focal_tap.press_seen = press_seen;
        xpp_focal_tap.sent_ms = sent_ms;
        xpp_focal_tap.sent_table = sent_table;
        xpp_focal_tap.sent_key = sent_key;
        xpp_focal_tap.sent_row = sent_row;
    }
    ++FM_XppFocal_tapProbe.requests;
    FM_XppFocal_tapProbe.last_kind = kind;
    FM_XppFocal_tapProbe.last_target = target;
    FM_FocalHost_schedule();
}

/* Start a handoff that walks stock to visible row `visible` of `tab`, through
 * every section level Focal shows, and presses OK there. */
void xpp_focal_tap_start_open(unsigned int tab, unsigned int visible)
{
    /* The visible row rides in the target's low byte; the model resolves the
     * section levels between the tab and it. */
    struct FM_XppFocalStockTarget target;
    if (!FM_XppFocal_menuStockTarget(tab, visible, &target)) return;
    xpp_focal_tap_start(XPP_FOCAL_TAP_OPEN, (tab << 8) | (visible & 0xffu));
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN) xpp_focal_tap.stock_target = target;
}

void FM_XppFocal_tapRow(unsigned int row)
{
    if (xpp_focal_own_ready) {
        if (FM_XppFocal_menuSectionActive() && !FM_XppFocal_menuTopLevel()) {
            /* A section page: the tapped row focuses and opens at once. */
            if (!FM_XppFocal_menuSectionFocus(row)) return;
            xpp_focal_tap_reveal_pending = 1;
            xpp_focal_input_sound();
            xpp_focal_own_section_activate();
            return;
        }
        if (!FM_XppFocal_menuFocusRow(row)) return;
        xpp_focal_tap_reveal_pending = 1;
        xpp_focal_input_sound();
        xpp_focal_own_activate();
        return;
    }
    xpp_focal_tap_start(XPP_FOCAL_TAP_ROW, row);
}

void FM_XppFocal_tapOption(unsigned int row)
{
    if (FM_XppFocal_menuOwnOption()) {
        xpp_focal_own_option_choose(row);
        return;
    }
    xpp_focal_tap_start(XPP_FOCAL_TAP_OPTION, row);
}

void FM_XppFocal_tapBack(void)
{
    if (Focalized_xt20NativeFnExit(0)) return;
    if (FM_XppFocal_menuOwnOption()) {
        xpp_focal_own_option_close();
        return;
    }
    if (xpp_focal_own_ready && !xpp_focal_hidden && FM_XppFocal_menuSectionActive()) {
        xpp_focal_own_section_back();
        return;
    }
    xpp_focal_tap_start(XPP_FOCAL_TAP_BACK, XPP_KEY_DISP_B);
}

void FM_XppFocal_tapQTile(unsigned int tile)
{
    if (!xpp_focal_q_mode || tile >= XPP_FOCAL_Q_TILES) return;
    xpp_focal_tap_start(XPP_FOCAL_TAP_Q_TILE, tile);
}

void FM_XppFocal_tapQDial(int steps)
{
    if (!xpp_focal_q_mode || !steps) return;
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_Q_DIAL || xpp_focal_tap.kind == XPP_FOCAL_TAP_Q_TILE) {
        xpp_focal_tap.dial_steps = xpp_focal_clamp_dial(xpp_focal_tap.dial_steps + steps);
        xpp_focal_tap.started_ms = FM_FocalHost_timestampMs();
        FM_FocalHost_schedule();
        return;
    }
    xpp_focal_tap_start(XPP_FOCAL_TAP_Q_DIAL, 0);
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_Q_DIAL)
        xpp_focal_tap.dial_steps = xpp_focal_clamp_dial(steps);
}

/* 1 while a Q tile or dial tap is still driving stock: a new step waits. */
int FM_XppFocal_tapQBusy(void)
{
    return xpp_focal_tap.kind == XPP_FOCAL_TAP_Q_TILE || xpp_focal_tap.kind == XPP_FOCAL_TAP_Q_DIAL;
}

void FM_XppFocal_tapQEditSlot(unsigned int slot)
{
    if (xpp_focal_qedit_mode != 1u || slot >= XPP_FOCAL_Q_TILES) return;
    xpp_focal_tap_start(XPP_FOCAL_TAP_QEDIT_SLOT, slot);
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_QEDIT_SLOT)
        xpp_focal_tap.open_on_focus = ((menu_node.row & (XPP_FOCAL_Q_TILES - 1u)) == slot) ? 1u : 0u;
}

int FM_XppFocal_tapSeeking(void)
{
    return xpp_focal_tap.kind == XPP_FOCAL_TAP_ROW;
}

int FM_XppFocal_tapTakeReveal(void)
{
    if (!xpp_focal_tap_reveal_pending) return 0;
    xpp_focal_tap_reveal_pending = 0;
    return 1;
}

int FM_XppFocal_tapDismissing(void)
{
    return xpp_focal_tap.kind == XPP_FOCAL_TAP_BACK && menu_node.key == xpp_focal_tap.origin_key;
}

/* The physical key can hold a queued press back. Recheck on the UI task
 * before either lib/menu or stock interprets that press. */
static int xpp_focal_tap_check_open_key(void)
{
    const struct menu_table *table = xpp_focal_tap.sent_table;
    unsigned int raw = xpp_focal_tap.sent_row;
    if (xpp_focal_tap.kind != XPP_FOCAL_TAP_OPEN || !xpp_focal_tap.in_flight) return 0;
    if (xpp_focal_open && menu_open && !ui_mode_pending && !xpp_focal_hidden &&
        menu_node.table == table && menu_node.key == xpp_focal_tap.sent_key &&
        menu_node.row == raw &&
        (!xpp_focal_tap.ok_sent ||
         (xpp_menu_current_row_selectable(raw) &&
          table->rows[raw].key == xpp_focal_tap.sent_entry.key &&
          table->rows[raw].child == xpp_focal_tap.sent_entry.child)))
        return 1;
    xpp_focal_tap_cancel(0);
    return 0;
}

static int xpp_focal_tap_cursor_key(unsigned int code)
{
    return code == XPP_KEY_UP || code == XPP_KEY_DOWN ||
        code == XPP_KEY_LEFT || code == XPP_KEY_RIGHT;
}

static void xpp_focal_tap_settle(void)
{
    unsigned int now = FM_FocalHost_timestampMs();
    xpp_focal_tap.wait_until_ms = now + XPP_FOCAL_TAP_TAB_SETTLE_MS;
    xpp_focal_tap_arm(XPP_FOCAL_TAP_TAB_SETTLE_MS);
}

static void xpp_focal_tap_send(unsigned int code, int is_ok)
{
    if (xpp_focal_tap.unsettled && (is_ok || !xpp_focal_tap_cursor_key(code))) {
        xpp_focal_tap.unsettled = 0;
        xpp_focal_tap_settle();
        return;
    }
    int status = xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN ?
        xpp_menu_post_checked_key(code, xpp_focal_tap_check_open_key) : xpp_menu_post_key(code);
    if (status != 0) {
        xpp_focal_tap_arm(50u);
        return;
    }
    ++xpp_focal_tap.steps;
    ++FM_XppFocal_tapProbe.keys_posted;
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_CLOSE && code == XPP_KEY_DISP_B) xpp_focal_close_requested();
    /* The next cursor key in the same table chains without the settle state. */
    xpp_focal_tap.unsettled = 0;
    xpp_focal_tap.in_flight = 1;
    xpp_focal_tap.sent_code = code;
    xpp_focal_tap.press_seen = 0;
    xpp_focal_tap.release_seen = 0;
    xpp_focal_tap.ok_sent = is_ok ? 1u : 0u;
    xpp_focal_tap.sent_ms = FM_FocalHost_timestampMs();
    xpp_focal_tap.sent_table = menu_node.table;
    xpp_focal_tap.sent_key = menu_node.key;
    xpp_focal_tap.sent_row = menu_node.row;
    xpp_focal_tap.sent_osd_screen = osd_current_screen;
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN && is_ok) {
        const struct menu_table *table = xpp_focal_tap.sent_table;
        xpp_focal_tap.sent_entry = table->rows[xpp_focal_tap.sent_row];
    }
    xpp_focal_follow();
    xpp_focal_tap_arm(XPP_FOCAL_TAP_RETRY_MS);
}

/* Inside the table the next step expects: focus stock's row directly (the
 * paced brief-2 walk is the fallback) and press OK. A step that is not the
 * last enters the next section, whose table the following pass resolves. */
static void xpp_focal_tap_open_row(unsigned int raw, int last)
{
    unsigned int visible_rows = xpp_menu_current_visible_row_count();
    unsigned int cur = xpp_menu_current_visible_cursor(), target;
    for (target = 0; target < visible_rows; ++target)
        if (xpp_menu_current_visible_row(target) == raw) break;
    if (!visible_rows || cur >= visible_rows || target == visible_rows ||
        !xpp_menu_current_row_selectable(raw)) {
        xpp_focal_tap_cancel(0);
        return;
    }
    /* Set stock's cursor fields directly, then press OK on the existing path.
     * A refusal or a row that does not read back as the target falls back to
     * walking stock one key per row. */
    if (cur != target && !(xpp_menu_focus_row(raw, target) && menu_node.row == raw &&
                           xpp_menu_current_visible_cursor() == target)) {
        xpp_focal_tap_send(cur < target ? XPP_KEY_DOWN : XPP_KEY_UP, 0);
        return;
    }
    if (menu_node.row != raw) {
        xpp_focal_tap_cancel(0);
        return;
    }
    xpp_focal_tap.entering = last ? 0u : 1u;
    xpp_focal_tap_send(XPP_KEY_EXE_M, 1);
}

/* The detent a touched Q arrow stands for: the rear dial's, which stock's Q
 * takes. TONE CURVE gives each dial a tone, and its arrows step HIGHLIGHTS,
 * the front dial's. */
static unsigned int xpp_focal_tap_dial_key(void)
{
    const int next = xpp_focal_tap.dial_steps > 0;
    if (&FM_ToneCurve_quick && xpp_menu_quick_selected(&FM_ToneCurve_quick))
        return next ? XPP_KEY_CMD2_R : XPP_KEY_CMD2_L;
    return next ? XPP_KEY_CMD_RIGHT : XPP_KEY_CMD_LEFT;
}

/* Shortest 4x4 torus step from cur to target on stock's wrapping Q grid. */
static unsigned int xpp_focal_grid_step_key(unsigned int cur, unsigned int target)
{
    unsigned int cr = (cur & (XPP_FOCAL_Q_TILES - 1u)) / XPP_FOCAL_Q_COLUMNS, cc = (cur & (XPP_FOCAL_Q_TILES - 1u)) % XPP_FOCAL_Q_COLUMNS;
    unsigned int tr = (target & (XPP_FOCAL_Q_TILES - 1u)) / XPP_FOCAL_Q_COLUMNS, tc = (target & (XPP_FOCAL_Q_TILES - 1u)) % XPP_FOCAL_Q_COLUMNS;
    unsigned int down = (tr + 4u - cr) & 3u, up = (cr + 4u - tr) & 3u;
    unsigned int right = (tc + 4u - cc) & 3u, left = (cc + 4u - tc) & 3u;
    if (cr != tr) return up < down ? XPP_KEY_UP : XPP_KEY_DOWN;
    if (cc != tc) return left < right ? XPP_KEY_LEFT : XPP_KEY_RIGHT;
    return 0;
}

/* Move stock's cursor of the open table to visible row `target`. The cursor is
 * set beside the target, on its own side, and one real key makes the last
 * step: stock and lib/menu then run what they run when a cursor arrives (a
 * value list applies the row it moves to). A list of 118 Fn functions was
 * walked key by key before, past the step limit and the timeout. A refused
 * jump leaves the cursor, and the key walks one row. */
static void xpp_focal_tap_approach(unsigned int cur, unsigned int target)
{
    const int down = cur < target;
    unsigned int beside = target, raw;
    while ((beside = down ? beside - 1u : beside + 1u) != cur) {
        raw = xpp_menu_current_visible_row(beside);
        if (raw != ~0u && xpp_menu_focus_row(raw, beside)) break;
    }
    xpp_focal_tap_send(down ? XPP_KEY_DOWN : XPP_KEY_UP, 0);
}

/* The row a list shows focused: a tapped choice at once, while stock's cursor
 * is still on its way. Following the cursor scrolled the list back to it. */
unsigned int FM_XppFocal_tapOptionRow(unsigned int cursor)
{
    return xpp_focal_tap.kind == XPP_FOCAL_TAP_OPTION && menu_node.table == xpp_focal_tap.origin_table &&
        menu_node.key == xpp_focal_tap.origin_key ? xpp_focal_tap.target : cursor;
}

/* Drive stock's menu toward the tapped target, one injected key at a time,
 * observing menu_node after each release. Runs on the UI task from xpp_focal_step. */
void xpp_focal_tap_step(void)
{
    unsigned int now, key, tabs;
    const void *table;
    int q_tap;
    int stock_tab;
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_NONE || xpp_focal_tap.kind == XPP_FOCAL_TAP_REFUSED) return;
    q_tap = xpp_focal_tap.kind == XPP_FOCAL_TAP_Q_TILE || xpp_focal_tap.kind == XPP_FOCAL_TAP_Q_DIAL;
    if (!xpp_focal_open || !xpp_focal_stock_seen || (q_tap ? !xpp_focal_q_mode : xpp_focal_q_mode)) {
        xpp_focal_tap_cancel(0);
        return;
    }
    now = FM_FocalHost_timestampMs();
    if (now - xpp_focal_tap.started_ms > XPP_FOCAL_TAP_TIMEOUT_MS) {
        ++FM_XppFocal_tapProbe.timed_out;
        xpp_focal_tap_cancel(0);
        return;
    }
    if (!menu_open || ui_mode_pending) {
        xpp_focal_tap.waiting_mode = 1;
        xpp_focal_tap.retries = 0;
        xpp_focal_tap_arm(XPP_FOCAL_TAP_MODE_POLL_MS);
        return;
    }
    if (xpp_focal_tap.waiting_mode) {
        xpp_focal_tap.waiting_mode = 0;
        if (xpp_focal_tap.kind != XPP_FOCAL_TAP_OPEN) xpp_focal_tap.in_flight = 0;
        xpp_focal_tap.wait_until_ms = now + XPP_FOCAL_TAP_MODE_SETTLE_MS;
        xpp_focal_tap_arm(XPP_FOCAL_TAP_MODE_SETTLE_MS);
        return;
    }
    if (xpp_focal_tap.in_flight) {
        if (xpp_focal_tap.kind == XPP_FOCAL_TAP_Q_DIAL) {
            if (!xpp_focal_tap.release_seen) {
                if (now - xpp_focal_tap.sent_ms < XPP_FOCAL_TAP_INFLIGHT_MS) {
                    xpp_focal_tap_arm(50u);
                    return;
                }
                xpp_focal_tap_cancel(0);
                return;
            }
            xpp_focal_tap.in_flight = 0;
            xpp_focal_tap.retries = 0;
            if (xpp_focal_tap.dial_steps > 0) --xpp_focal_tap.dial_steps;
            else if (xpp_focal_tap.dial_steps < 0) ++xpp_focal_tap.dial_steps;
            if (!xpp_focal_tap.dial_steps) {
                xpp_focal_tap_finish(1);
                return;
            }
            xpp_focal_tap.wait_until_ms = now + XPP_FOCAL_TAP_TAB_SETTLE_MS;
            xpp_focal_tap_arm(XPP_FOCAL_TAP_TAB_SETTLE_MS);
            return;
        }
        int moved = menu_node.table != xpp_focal_tap.sent_table ||
            menu_node.key != xpp_focal_tap.sent_key || menu_node.row != xpp_focal_tap.sent_row ||
            xpp_focal_hidden || Focalized_xt20ImageQualityPageIndex() != 0;
        if (!xpp_focal_tap.release_seen) {
            /* A held camera key can defer a pair. Posting it again would
             * execute both copies after the release. */
            if (xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN ||
                now - xpp_focal_tap.sent_ms < XPP_FOCAL_TAP_INFLIGHT_MS) {
                xpp_focal_tap_arm(50u);
                return;
            }
            /* An OK key that never saw its release must never be retried. */
            if (xpp_focal_tap.ok_sent) {
                xpp_focal_tap_cancel(0);
                return;
            }
            xpp_focal_tap.in_flight = 0;
            if (++xpp_focal_tap.retries > XPP_FOCAL_TAP_MAX_RETRIES) {
                xpp_focal_tap_cancel(0);
                return;
            }
            ++FM_XppFocal_tapProbe.retries;
        } else if (xpp_focal_tap.ok_sent && xpp_focal_tap.kind != XPP_FOCAL_TAP_OPTION) {
            if (xpp_focal_tap.entering) {
                /* The OK enters a section: stock settles into its table before
                 * the walker reads the visible rows there. */
                xpp_focal_tap.entering = 0;
                xpp_focal_tap.ok_sent = 0;
                xpp_focal_tap.started_ms = now;
                xpp_focal_tap.in_flight = 0;
                xpp_focal_tap.retries = 0;
                xpp_focal_tap.wait_until_ms = now + XPP_FOCAL_TAP_TAB_SETTLE_MS;
                xpp_focal_tap_arm(XPP_FOCAL_TAP_TAB_SETTLE_MS);
                return;
            }
            /* An OK that left stock's table, key and menu screen in place
             * opened a dialog over them (FORMAT, RESET, DELETE COPYRIGHT INFO):
             * stock's own screen, which the page must not cover. A row that
             * left the menu (FOCUS AREA) cleared menu_open or changed
             * osd_current_screen; a mod's action row also stays in place, but
             * its item took the OK and stock opened nothing. */
            if (xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN &&
                menu_open &&
                osd_current_screen == xpp_focal_tap.sent_osd_screen &&
                menu_node.table == xpp_focal_tap.sent_table &&
                menu_node.key == xpp_focal_tap.sent_key &&
                menu_node.row == xpp_focal_tap.sent_row &&
                !xpp_menu_row_is_action(xpp_focal_tap.sent_entry.key)) {
                xpp_focal_open_confirmation_from_node();
            }
            if (xpp_focal_tap.live_option_table) {
                (void)Focalized_xt20ImageQualityBack();
                FM_FocalHost_redraw();
            }
            xpp_focal_tap_finish(1);
            return;
        } else if (moved) {
            if (xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN) xpp_focal_tap.started_ms = now;
            xpp_focal_tap.in_flight = 0;
            xpp_focal_tap.retries = 0;
            if (xpp_focal_tap.ok_sent) {
                xpp_focal_tap_finish(1);
                return;
            }
            int same_table_cursor = xpp_focal_tap_cursor_key(xpp_focal_tap.sent_code) &&
                menu_node.table == xpp_focal_tap.sent_table &&
                menu_node.key == xpp_focal_tap.sent_key;
            if (xpp_focal_tap.kind == XPP_FOCAL_TAP_TAB || xpp_focal_tap.kind == XPP_FOCAL_TAP_PARK ||
                xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN) {
                /* A tab, a table or a row changed: stock settles its cursor
                 * map before the walker reads it again. A handoff on a
                 * non-first row used to cancel here because the tab's map was
                 * not filled yet. Between cursor keys of one table the next
                 * key chains as soon as the previous one was consumed; the
                 * settle waits for the next non-cursor key or final OK. */
                if (!same_table_cursor) {
                    xpp_focal_tap_settle();
                    return;
                }
                xpp_focal_tap.unsettled = 1;
                xpp_focal_tap_arm(1u);
                return;
            }
            if (xpp_focal_tap.kind == XPP_FOCAL_TAP_OPTION || xpp_focal_tap.kind == XPP_FOCAL_TAP_FN_FOCUS ||
                xpp_focal_tap.kind == XPP_FOCAL_TAP_FN_OPEN) {
                if (!same_table_cursor) {
                    xpp_focal_tap.wait_until_ms = now + XPP_FOCAL_TAP_OPTION_SETTLE_MS;
                    xpp_focal_tap_arm(XPP_FOCAL_TAP_OPTION_SETTLE_MS);
                    return;
                }
                xpp_focal_tap.unsettled = 1;
                xpp_focal_tap_arm(1u);
                return;
            }
        } else if (now - xpp_focal_tap.sent_ms < XPP_FOCAL_TAP_RETRY_MS) {
            unsigned int rem = XPP_FOCAL_TAP_RETRY_MS - (now - xpp_focal_tap.sent_ms);
            xpp_focal_tap_arm(rem ? rem : 1u);
            return;
        } else {
            /* Never repeat an activation. A released directional key can
             * be retried if the live node still matches the next step. */
            if (xpp_focal_tap.ok_sent) {
                xpp_focal_tap_cancel(0);
                return;
            }
            xpp_focal_tap.in_flight = 0;
            if (++xpp_focal_tap.retries > XPP_FOCAL_TAP_MAX_RETRIES) {
                xpp_focal_tap_cancel(0);
                return;
            }
            ++FM_XppFocal_tapProbe.retries;
        }
    }
    if (xpp_focal_tap.wait_until_ms) {
        if ((int)(now - xpp_focal_tap.wait_until_ms) < 0) {
            unsigned int rem = xpp_focal_tap.wait_until_ms - now;
            xpp_focal_tap_arm(rem > 200u ? 200u : rem);
            return;
        }
        xpp_focal_tap.wait_until_ms = 0;
    }
    if (xpp_focal_tap.steps >= XPP_FOCAL_TAP_MAX_STEPS) {
        xpp_focal_tap_cancel(0);
        return;
    }
    if (xpp_focal_hidden ||
        (Focalized_xt20ImageQualityPageIndex() != 0 && xpp_focal_tap.kind != XPP_FOCAL_TAP_PARK &&
         !xpp_focal_tap.live_option_table)) {
        xpp_focal_tap_cancel(0);
        return;
    }
    table = menu_node.table;
    key = menu_node.key;
    tabs = FM_XppFocal_menuTabCount();
    stock_tab = FM_XppMenu_tabOfKey(key);
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_TAB || xpp_focal_tap.kind == XPP_FOCAL_TAP_PARK ||
        xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN) {
        unsigned int target_tab = xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN ? xpp_focal_tap.target >> 8 :
                                                                  xpp_focal_tap.target;
        if (target_tab >= tabs) {
            xpp_focal_tap_cancel(0);
            return;
        }
#ifdef XPP_FOCAL_DIRECT_MODE_SWITCH
        if (xpp_focal_tap.kind != XPP_FOCAL_TAP_TAB) {
            if (FM_XppFocal_modeCrosses(FM_XppMenu_tabKey(target_tab) == XPP_FOCAL_SETUP_TAB_KEY, ui_mode)) {
                xpp_focal_tap.mode_switched =
                    FM_XppFocal_modeSwitch(xpp_focal_tab_mode(target_tab)) == FM_XPP_MODE_SWITCH_STARTED;
                xpp_focal_tap_arm(XPP_FOCAL_TAP_MODE_POLL_MS);
                return;
            }
            /* The page needs stock's mode, not its tab. */
            if (xpp_focal_tap.kind == XPP_FOCAL_TAP_PARK && xpp_focal_tap.mode_switched) {
                xpp_focal_tap_parked();
                return;
            }
        }
#endif
        if (xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN) {
            if (xpp_focal_tap.live_option_table == table) {
                xpp_focal_tap_open_row(xpp_focal_tap.live_option_raw, 1);
                return;
            }
            if (Focalized_xt20ImageQualityFn()) {
                xpp_focal_tap_cancel(0);
                return;
            }
            /* The model knows which row stock must open next for the page
             * Focal shows; stock's own table and key tell whether it is on the
             * way already (it may be deeper than the first level). */
            int last = 0;
            unsigned int raw = FM_XppFocal_menuSectionNext(
                target_tab, xpp_focal_tap.target & 0xffu, table, key, &last);
            if (raw != ~0u) {
                if (last) {
                    const struct FM_XppFocalStockTarget *expected = &xpp_focal_tap.stock_target;
                    const struct menu_table *parent = table;
                    if (table != expected->table || raw != expected->raw ||
                        raw >= xpp_menu_current_raw_row_count() ||
                        parent->rows[raw].key != expected->key ||
                        parent->rows[raw].child != expected->child) {
                        xpp_focal_tap_cancel(0);
                        return;
                    }
                }
                xpp_focal_tap_open_row(raw, last && !xpp_focal_tap.live_option_table);
                return;
            }
            if (key == FM_XppMenu_tabKey(target_tab) &&
                FM_XppFocal_menu_is_tab(table, target_tab)) {
                xpp_focal_tap_cancel(0);
                return;
            }
        } else if (key == FM_XppMenu_tabKey(target_tab) &&
                   FM_XppFocal_menu_is_tab(table, target_tab)) {
            if (xpp_focal_tap.kind == XPP_FOCAL_TAP_PARK) xpp_focal_tap_parked();
            else xpp_focal_tap_finish(1);
            return;
        }
        if (key == XPP_FOCAL_MENU_TAB_LIST_KEY) {
            int cur_tab = FM_XppFocal_menuTabOfListRow(table, menu_node.row);
            unsigned int list_count, cur_row, r, s, down_steps, up_steps, dir_key;
            int target_row = -1, setup_row = -1;
            int down_hits_setup = 0, up_hits_setup = 0;
            if (cur_tab == (int)target_tab) {
                if (xpp_focal_tap.kind == XPP_FOCAL_TAP_PARK) xpp_focal_tap_parked();
                else xpp_focal_tap_send(XPP_KEY_RIGHT, 0);
                return;
            }
            list_count = xpp_menu_current_raw_row_count();
            cur_row = menu_node.row;
            if (!list_count || list_count > 16u || cur_row >= list_count) {
                xpp_focal_tap_cancel(0);
                return;
            }
            for (r = 0; r < list_count; ++r) {
                int t = FM_XppFocal_menuTabOfListRow(table, r);
                if (t == (int)target_tab) target_row = (int)r;
                if (t >= 0 && FM_XppMenu_tabKey((unsigned int)t) == XPP_FOCAL_SETUP_TAB_KEY) setup_row = (int)r;
            }
            /* Stock skips its own MY MENU while that is empty: the walk would go round it.
             * The other tabs also read as not selectable from the other mode, where the
             * walk is what brings stock back. */
            if (target_row < 0 || xpp_focal_walk_refused(xpp_focal_tap.kind, target_tab) ||
                (target_tab == XPP_FOCAL_MENU_MY_TAB &&
                 !xpp_menu_current_row_selectable((unsigned int)target_row))) {
                xpp_focal_tap_cancel(0);
                return;
            }
            down_steps = ((unsigned int)target_row + list_count - cur_row) % list_count;
            up_steps = (cur_row + list_count - (unsigned int)target_row) % list_count;
            if (setup_row >= 0) {
                for (s = 1; s < down_steps; ++s)
                    if ((cur_row + s) % list_count == (unsigned int)setup_row)
                        down_hits_setup = 1;
                for (s = 1; s < up_steps; ++s)
                    if ((cur_row + list_count - s) % list_count == (unsigned int)setup_row)
                        up_hits_setup = 1;
            }
            if (down_hits_setup != up_hits_setup)
                dir_key = down_hits_setup ? XPP_KEY_UP : XPP_KEY_DOWN;
            else
                dir_key = up_steps < down_steps ? XPP_KEY_UP : XPP_KEY_DOWN;
            xpp_focal_tap_send(dir_key, 0);
            return;
        }
        if (stock_tab >= 0 && (unsigned int)stock_tab < tabs &&
            FM_XppFocal_menu_is_tab(table, (unsigned int)stock_tab)) {
            xpp_focal_tap_send(XPP_KEY_LEFT, 0);
            return;
        }
        xpp_focal_tap_cancel(0);
        return;
    }
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_ROW) {
        unsigned int visible_rows, cur, target_raw;
        if (key == XPP_FOCAL_MENU_TAB_LIST_KEY) {
            xpp_focal_tap_send(XPP_KEY_RIGHT, 0);
            return;
        }
        if (xpp_focal_tap.origin_key == XPP_FOCAL_MENU_TAB_LIST_KEY) {
            xpp_focal_tap.origin_table = table;
            xpp_focal_tap.origin_key = key;
        }
        if (table != xpp_focal_tap.origin_table || key != xpp_focal_tap.origin_key) {
            xpp_focal_tap_cancel(0);
            return;
        }
        visible_rows = xpp_menu_current_visible_row_count();
        cur = xpp_menu_current_visible_cursor();
        target_raw = xpp_menu_current_visible_row(xpp_focal_tap.target);
        if (!visible_rows || cur >= visible_rows || xpp_focal_tap.target >= visible_rows ||
            target_raw == ~0u || !xpp_menu_current_row_selectable(target_raw)) {
            xpp_focal_tap_cancel(0);
            return;
        }
        if (cur == xpp_focal_tap.target) {
            xpp_focal_tap_reveal_pending = 1;
            if (xpp_focal_page_choice(cur)) {
                xpp_focal_tap_finish(1);
                return;
            }
            xpp_focal_tap_send(XPP_KEY_EXE_M, 1);
            return;
        }
        xpp_focal_tap_approach(cur, xpp_focal_tap.target);
        return;
    }
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_OPTION || xpp_focal_tap.kind == XPP_FOCAL_TAP_FN_FOCUS ||
        xpp_focal_tap.kind == XPP_FOCAL_TAP_FN_OPEN) {
        unsigned int visible_rows, cur, target_raw;
        if (table != xpp_focal_tap.origin_table || key != xpp_focal_tap.origin_key) {
            xpp_focal_tap_cancel(0);
            return;
        }
        visible_rows = xpp_menu_current_visible_row_count();
        cur = xpp_menu_current_visible_cursor();
        target_raw = xpp_menu_current_visible_row(xpp_focal_tap.target);
        if (!visible_rows || cur >= visible_rows || xpp_focal_tap.target >= visible_rows ||
            target_raw == ~0u || !xpp_menu_current_row_selectable(target_raw)) {
            xpp_focal_tap_cancel(0);
            return;
        }
        if (cur == xpp_focal_tap.target) {
            if (xpp_focal_tap.kind == XPP_FOCAL_TAP_FN_FOCUS) xpp_focal_tap_finish(1);
            else xpp_focal_tap_send(xpp_focal_tap.kind == XPP_FOCAL_TAP_FN_OPEN ?
                              XPP_KEY_RIGHT : XPP_KEY_EXE_M, 1);
            return;
        }
        xpp_focal_tap_approach(cur, xpp_focal_tap.target);
        return;
    }
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_BACK) {
        if (table != xpp_focal_tap.origin_table || key != xpp_focal_tap.origin_key) {
            xpp_focal_tap_finish(1);
            return;
        }
        xpp_focal_tap_send(xpp_focal_tap.target, 0);
        return;
    }
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_CLOSE) {
        /* BACK on the tab list closes stock's menu: sent once, never retried. */
        if (key == XPP_FOCAL_MENU_TAB_LIST_KEY) {
            xpp_focal_tap_send(XPP_KEY_DISP_B, 1);
            return;
        }
        if (stock_tab >= 0 && (unsigned int)stock_tab < tabs &&
            FM_XppFocal_menu_is_tab(table, (unsigned int)stock_tab)) {
            xpp_focal_tap_send(XPP_KEY_LEFT, 0);
            return;
        }
        xpp_focal_tap_cancel(0);
        return;
    }
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_Q_TILE) {
        unsigned int cur = menu_node.row & (XPP_FOCAL_Q_TILES - 1u), step_key;
        if (!FM_XppFocal_qTable(table, key) || xpp_focal_tap.target >= XPP_FOCAL_Q_TILES) {
            xpp_focal_tap_cancel(0);
            return;
        }
        if (cur == xpp_focal_tap.target) {
            if (xpp_focal_tap.dial_steps) {
                xpp_focal_tap.kind = XPP_FOCAL_TAP_Q_DIAL;
                xpp_focal_tap_send(xpp_focal_tap_dial_key(), 1);
                return;
            }
            xpp_focal_tap_finish(1);
            return;
        }
        step_key = xpp_focal_grid_step_key(cur, xpp_focal_tap.target);
        if (!step_key) {
            xpp_focal_tap_finish(1);
            return;
        }
        xpp_focal_tap_send(step_key, 0);
        return;
    }
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_Q_DIAL) {
        if (!FM_XppFocal_qTable(table, key)) {
            xpp_focal_tap_cancel(0);
            return;
        }
        if (!xpp_focal_tap.dial_steps) {
            xpp_focal_tap_finish(1);
            return;
        }
        xpp_focal_tap_send(xpp_focal_tap_dial_key(), 1);
        return;
    }
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_QEDIT_SLOT) {
        unsigned int cur = menu_node.row & (XPP_FOCAL_Q_TILES - 1u);
        unsigned int cr = cur / XPP_FOCAL_Q_COLUMNS, cc = cur % XPP_FOCAL_Q_COLUMNS;
        unsigned int tr = xpp_focal_tap.target / XPP_FOCAL_Q_COLUMNS, tc = xpp_focal_tap.target % XPP_FOCAL_Q_COLUMNS;
        if (!FM_XppFocal_qEditGridTable(table, key) || xpp_focal_tap.target >= XPP_FOCAL_Q_TILES) {
            xpp_focal_tap_cancel(0);
            return;
        }
        if (cur == xpp_focal_tap.target) {
            if (xpp_focal_tap.open_on_focus) {
                xpp_focal_tap.open_on_focus = 0;
                xpp_focal_tap_send(XPP_KEY_EXE_M, 1);
                return;
            }
            xpp_focal_tap_finish(1);
            return;
        }
        if (cr != tr) xpp_focal_tap_send(cr < tr ? XPP_KEY_DOWN : XPP_KEY_UP, 0);
        else xpp_focal_tap_send(cc < tc ? XPP_KEY_RIGHT : XPP_KEY_LEFT, 0);
        return;
    }
}
