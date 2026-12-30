#include "scene_cover.h"
#include "menu_model.h"
#include "confirmation.h"
#include "xpp_focal_body.h"
#include "iq_provider.h"
#include "fm_features.h"
#include "fm_xpp_menu_rows.h"
#include "fm_focal_host_renderer.h"
#include "focal_ui.h"
#include "xpp_gl.h"
#include "fm_hook.h"
#include "xpp_menu_cursor.h"

extern volatile unsigned char ui_mode, ui_mode_pending, menu_open;
extern int FM_XppFocal_qTable(const void *table, unsigned int key);
extern int FM_XppFocal_menuMirrorsTable(const void *table, unsigned int key, unsigned int row);
extern int FM_XppFocal_menuTabOfListRow(const void *table, unsigned int row);
extern int FM_XppFocal_menu_is_tab(const void *table, unsigned int tab);

/* The native scene behind a returning Focal page can still be the
 * screen Focal handed off to. One UILIB render must complete before we
 * suppress that page's native draws again. */
static struct {
    unsigned int handoff, restored, in_flight;
} xpp_focal_native_scene;

void xpp_focal_native_handoff_begin(void)
{
    __atomic_add_fetch(&xpp_focal_native_scene.handoff, 1u, __ATOMIC_RELEASE);
}

extern void xt20_ui_scene_completed(void);

extern void xt20_rec_menu_scene_empty_reply(void);
extern FM_XppFocalMenuReply volatile xt20_ui_scene_reply;
extern volatile unsigned char xt20_ui_scene_effect_active;
extern volatile unsigned char vglib_scene_active, vglib_scene_pending, vglib_scene_requested;

volatile unsigned int FM_XppFocal_stockMenuSkips;

/* VGLIB runs this after the native output pass. Capture the request's
 * generation before UILIB clears its in-progress flag and admits another. */
__attribute__((used, noinline)) static void xpp_focal_native_restore_aligned(void)
{
    const unsigned int handoff =
        __atomic_load_n(&xpp_focal_native_scene.in_flight, __ATOMIC_ACQUIRE);
    __atomic_store_n(&xpp_focal_native_scene.restored, handoff, __ATOMIC_RELEASE);
    xt20_ui_scene_completed();
}
FM_ALIGNED_CALLBACK(xpp_focal_native_restore_done, xpp_focal_native_restore_aligned)

static int xpp_focal_stock_scene_stable(void)
{
    /* VGLIB applies a change of selector when it handles the request.
     * The queued selector must already name this panel's single OSD pass. */
    const unsigned int scene = FM_xpp_window_panel() == FM_XPP_PANEL_EVF ?
        XPP_FOCAL_EVF_SCENE : XPP_FOCAL_LCD_SCENE;
    return vglib_scene_requested == scene && vglib_scene_pending == scene &&
        vglib_scene_active == scene;
}

static int xpp_focal_stock_page_covered(void)
{
    const unsigned int key = menu_node.key;
    const void *table = menu_node.table;
    if (!xpp_focal_open || !xpp_focal_stock_seen || xpp_focal_hidden || xpp_focal_fn_closing ||
        (ui_mode != XPP_UI_MODE_REC && ui_mode != XPP_UI_MODE_SETUP_REC) ||
        !menu_open || xpp_focal_native_dialog() || FM_FEATURE_HIDDEN())
        return 0;
    /* Film owns the overlay on both panels. Its native cursor and preview
     * still run, and the submit's completion advances the stock transaction. */
    if (Focalized_xt20ImageQualityFn() ||
        (Focalized_xt20NativeFn() && Focalized_xt20ImageQualityPageIndex()))
        return (Focalized_xt20NativeFilmFn() || FM_xpp_window_panel() == FM_XPP_PANEL_EVF) &&
            Focalized_xt20ImageQualityFnSelector(table, key);
    /* The final OK of a handoff may open stock's own screen or dialog: while
     * it is in flight, stock draws that itself. */
    if (xpp_focal_tap_holds_page()) return 1;
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN) return 0;
    if (xpp_focal_qedit_at(table, key)) return 1;
    /* Focal's Q and Q editor replace stock's: both drawing left stock's VGLIB
     * busy and the page's stock artwork never prepared. */
    if (xpp_focal_q_mode) return FM_XppFocal_qTable(table, key);
    if (FM_XppFocal_menuMirrorsTable(table, key, menu_node.row)) return 1;
    if (key == XPP_FOCAL_MENU_TAB_LIST_KEY)
        return FM_XppFocal_menuTabOfListRow(table, menu_node.row) >= 0;
    int tab = FM_XppMenu_tabOfKey(key);
    return tab >= 0 && FM_XppFocal_menu_is_tab(table, (unsigned int)tab);
}

/* Stock opens MENU, Q and Fn selectors before Focal presents its page.
 * Complete their eligible scene passes without drawing so the panel keeps
 * the shooting screen until Focal presents. A declined entry or refused
 * lease ends the skip and requests a stock redraw. */
enum { XPP_FOCAL_ENTRY_SKIP_MS = 1500 };
volatile unsigned int FM_XppFocal_entrySceneSkips;
static unsigned int xpp_focal_entry_skip, xpp_focal_entry_since, xpp_focal_entry_skipped;
static unsigned int xpp_focal_q_entry_cover;
static const void *xpp_focal_entry_fn_table;
static unsigned int xpp_focal_entry_fn_key;

int xpp_focal_fn_entry_selector(const void *table, unsigned int key)
{
    if (xpp_focal_open || !menu_open || ui_mode != XPP_UI_MODE_REC || xpp_focal_pending ||
        !xpp_focal_input_ready() || FM_FEATURE_HIDDEN())
        return 0;
    return Focalized_xt20ImageQualityFnSelector(table, key);
}

static int xpp_focal_entry_fn_current(void)
{
    return xpp_focal_entry_fn_table && menu_open && menu_node.table == xpp_focal_entry_fn_table &&
        menu_node.key == xpp_focal_entry_fn_key;
}

static int xpp_focal_entry_skips_scene(void)
{
    if (!xpp_focal_entry_skip || FM_FEATURE_HIDDEN() || FM_FocalHost_failed() ||
        (ui_mode != XPP_UI_MODE_REC && ui_mode != XPP_UI_MODE_SETUP_REC))
        return 0;
    /* A reopening menu can supply the native frame that replaces the old
     * Focal scanout. Let stock draw until that scanout has been released. */
    const struct FM_GLDisplay *display = FM_FocalRenderer_glDisplay();
    const enum FM_GLDisplayState state = FM_GLDisplay_state(display);
    if (state == FM_GL_CLOSING ||
        (state == FM_GL_CLOSED && !FM_GLDisplay_released(display)))
        return 0;
    /* A page that closed while hidden leaves xpp_focal_hidden set until the
     * next one opens: it says nothing about a selector opening now. */
    if (xpp_focal_entry_fn_table &&
        (!xpp_focal_entry_fn_current() || (xpp_focal_open && xpp_focal_hidden) || xpp_focal_fn_closing))
        return 0;
    if (FM_FocalHost_timestampMs() - xpp_focal_entry_since > XPP_FOCAL_ENTRY_SKIP_MS) return 0;
    return !(xpp_focal_open && FM_XppGL_onScreen());
}

void xpp_focal_entry_begin(const void *fn_table, unsigned int fn_key)
{
    if (fn_table && xpp_focal_entry_fn_current()) return;
    xpp_focal_entry_fn_table = fn_table;
    xpp_focal_entry_fn_key = fn_key;
    xpp_focal_entry_since = FM_FocalHost_timestampMs();
    xpp_focal_entry_skip = 1;
}

/* Also read at the output-1 commit boundary, in interrupt context. */
__attribute__((target("general-regs-only")))
int FM_XppFocal_setupEntryCover(void)
{
    unsigned int pending = ui_mode_pending;
    return __atomic_load_n(&xpp_focal_q_entry_cover, __ATOMIC_ACQUIRE) &&
        (pending ? pending : ui_mode) == XPP_UI_MODE_SETUP_REC;
}

/* The skip is over: without the page's frame on the panel, stock must draw
 * its own screen again. */
void xpp_focal_entry_end(void)
{
    const int covered_setup = FM_XppFocal_setupEntryCover();
    __atomic_store_n(&xpp_focal_q_entry_cover, 0u, __ATOMIC_RELEASE);
    xpp_focal_entry_skip = 0;
    const int skipped = __atomic_exchange_n(&xpp_focal_entry_skipped, 0u, __ATOMIC_ACQ_REL);
    if ((skipped || covered_setup) && (!xpp_focal_open || !FM_XppGL_onScreen()))
        FM_XppGL_stockSceneRedraw();
}

/* A row opened a stock screen of its own. Stock's UILIB still holds the page
 * it left: its next passes draw that page and then the page dimming for the
 * change, about 500 ms each, before the first pass of the new screen. Focal's
 * last frame stays over stock (the hidden cover) and those passes complete
 * without drawing. The new screen is the first pass after the effect. If stock
 * starts no effect (it began one up to 240 ms after its last pass in the
 * emulator) and sends nothing more, ask for one pass of what it holds. */
enum { XPP_FOCAL_ARRIVAL_QUIET_MS = 600, XPP_FOCAL_ARRIVAL_MS = 2000 };
volatile unsigned int FM_XppFocal_arrivalSceneSkips;
static struct {
    unsigned int active, effect_seen, since_ms, last_ms;
} xpp_focal_arrival;

void xpp_focal_arrival_begin(void)
{
    if (__atomic_load_n(&xpp_focal_arrival.active, __ATOMIC_ACQUIRE)) return;
    xpp_focal_arrival.effect_seen = 0;
    xpp_focal_arrival.since_ms = xpp_focal_arrival.last_ms = FM_FocalHost_timestampMs();
    __atomic_store_n(&xpp_focal_arrival.active, 1u, __ATOMIC_RELEASE);
    FM_XppGL_awaitStockScene(1);
}

static int xpp_focal_arrival_end(void)
{
    FM_XppGL_awaitStockScene(0);
    return __atomic_exchange_n(&xpp_focal_arrival.active, 0u, __ATOMIC_ACQ_REL) != 0;
}

static int xpp_focal_arrival_skips_scene(void)
{
    const FM_XppFocalMenuReply reply = xt20_ui_scene_reply;
    /* Stock can submit between the final OK and the step that hides Focal. */
    if (xpp_focal_open && menu_open && xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN &&
        xpp_focal_tap.ok_sent && !xpp_focal_tap.entering && xpp_focal_tap.press_seen &&
        !xpp_focal_native_dialog() &&
        (menu_node.table != xpp_focal_tap.sent_table || menu_node.key != xpp_focal_tap.sent_key))
        xpp_focal_arrival_begin();
    if (!xpp_focal_open || !__atomic_load_n(&xpp_focal_arrival.active, __ATOMIC_ACQUIRE)) return 0;
    const int effect = xt20_ui_scene_effect_active != 0;
    if (!menu_open || xpp_focal_native_dialog() || FM_FEATURE_HIDDEN() || FM_FocalHost_failed() ||
        (reply && reply != xt20_rec_menu_scene_empty_reply) ||
        (!effect && xpp_focal_arrival.effect_seen) ||
        FM_FocalHost_timestampMs() - xpp_focal_arrival.since_ms > XPP_FOCAL_ARRIVAL_MS) {
        (void)xpp_focal_arrival_end();
        return 0;
    }
    if (effect) xpp_focal_arrival.effect_seen = 1;
    xpp_focal_arrival.last_ms = FM_FocalHost_timestampMs();
    return 1;
}

/* UI task, after the step has followed stock's menu. */
void xpp_focal_arrival_update(void)
{
    if (!__atomic_load_n(&xpp_focal_arrival.active, __ATOMIC_ACQUIRE)) return;
    if (!xpp_focal_open || !xpp_focal_hidden) {
        (void)xpp_focal_arrival_end(); /* closed, or Focal's own page is back */
        return;
    }
    const unsigned int now = FM_FocalHost_timestampMs();
    if (menu_open && now - xpp_focal_arrival.since_ms <= XPP_FOCAL_ARRIVAL_MS &&
        (xpp_focal_arrival.effect_seen || xt20_ui_scene_effect_active ||
         now - xpp_focal_arrival.last_ms < XPP_FOCAL_ARRIVAL_QUIET_MS)) {
        xpp_focal_tap_arm(50u);
        return;
    }
    if (xpp_focal_arrival_end()) FM_XppGL_stockSceneRedraw();
}

/* Slot 4 redraws can paint the editor before UILIB's first menu pass.
 * The native completion still runs when the Focal entry covers the draw. */
int FM_XppFocal_handleEntryRedraw(const volatile unsigned char *output,
                                 unsigned int slot, FM_XppFocalRedrawReply done,
                                 FM_XppFocalRedrawSubmit submit)
{
    const int q = FM_XppFocal_setupEntryCover() && !FM_XppGL_onScreen();
    if (slot != XPP_FOCAL_ENTRY_REDRAW_SLOT || !q || FM_FEATURE_HIDDEN())
        return submit(output, slot, done);
    __atomic_store_n(&xpp_focal_entry_skipped, 1u, __ATOMIC_RELEASE);
    if (done) done(output);
    FM_XppGL_stockSkipped();
    FM_FocalHost_schedule();
    return 0;
}
/* After power-on or BACK a held Fn finds no stock window: one native pass, under the cover, puts it up. */
static int xpp_focal_entry_needs_window(const void *table, unsigned int key)
{
    if (!FM_XppFocal_fnListTable(table, key) || FM_xpp_window_available()) return 0;
    xpp_focal_entry_arm_q();
    FM_FocalHost_schedule();
    return FM_XppFocal_setupEntryCover();
}

/* Complete a replaced UILIB submit through its native reply. */
int FM_XppFocal_handleMenuSubmit(const volatile unsigned char *output,
                                unsigned int slot, FM_XppFocalMenuReply done,
                                FM_XppFocalMenuSubmit submit)
{
    if (slot != XPP_FOCAL_MENU_SUBMIT_SLOT || done != xt20_ui_scene_completed)
        return submit(output, slot, done);
    /* Fn can submit before the Focal step that opens the picker. Use the
     * same route test here, after confirming this is an ordinary menu pass. */
    const FM_XppFocalMenuReply entry_reply = xt20_ui_scene_reply;
    const void *table = menu_node.table;
    const unsigned int key = menu_node.key;
    /* Held Q starts the SETUP_REC scene before it publishes the editor
     * node. Cover the opening effect on that leg as well as the grid. */
    const int qedit_starting = !xpp_focal_open && xpp_focal_pending &&
        xpp_focal_pending_ms == XPP_FOCAL_PENDING_Q_MS &&
        (ui_mode == XPP_UI_MODE_SETUP_REC || ui_mode_pending == XPP_UI_MODE_SETUP_REC);
    const int entry_qedit = qedit_starting || xpp_focal_qedit_at(table, key);
    const int tab = FM_XppMenu_tabOfKey(key);
    const int entry_tab = menu_open && (key == XPP_FOCAL_MENU_TAB_LIST_KEY ?
        FM_XppFocal_menuTabOfListRow(table, menu_node.row) >= 0 :
        tab >= 0 && FM_XppFocal_menu_is_tab(table, (unsigned int)tab));
    if (entry_qedit || !entry_reply || entry_reply == xt20_rec_menu_scene_empty_reply) {
        /* The native walk changes the active screen before it starts live
         * view. Those menu passes are intermediate screens of this slider.
         * Once REC is live, allow stock to recover if the overlay stalls. */
        if (entry_qedit && !xpp_focal_entry_skips_scene() &&
            (qedit_starting || xpp_focal_qedit_can_enter(table, key)))
            xpp_focal_entry_begin(0, 0);
        else if (!xt20_ui_scene_effect_active && !xpp_focal_entry_skip && !xpp_focal_entry_fn_current() &&
            xpp_focal_fn_entry_selector(table, key)) {
            xpp_focal_entry_begin(table, key);
            /* The step opens the picker, also when this pass stays stock's. */
            FM_FocalHost_schedule();
        }
        /* A route opens stock's menu without a MENU key (Fn RECIPES, IMPORT
         * RECIPE): its list is an intermediate screen as well. */
        else if (!xpp_focal_open && !xpp_focal_entry_skip && xpp_focal_route_entry_due())
            xpp_focal_entry_begin(0, 0);
        /* An opening effect can submit the root menu or Q editor before
         * Focal's first frame. Their native replies still have to finish. */
        if (xpp_focal_entry_skips_scene() && !xpp_focal_entry_needs_window(table, key) &&
            (!xt20_ui_scene_effect_active || entry_tab || entry_qedit)) {
            __atomic_store_n(&xpp_focal_entry_skipped, 1u, __ATOMIC_RELEASE);
            ++FM_XppFocal_entrySceneSkips;
            done();
            FM_XppGL_stockSkipped();
            FM_FocalHost_schedule();
            return 0;
        }
    }
    /* Stock's Q screen is open with no page over it (the editor-exit close
     * fired during stock's Q-open lag, after the press was already handled):
     * wake the step so it opens over Q as the pending path would. This
     * submit still goes to stock; the step's first frame covers the next. */
    if (!xpp_focal_open && menu_open && ui_mode == XPP_UI_MODE_REC && xpp_focal_q_reopen_due() &&
        !FM_FocalHost_failed() && !FM_FEATURE_HIDDEN() &&
        FM_XppFocal_qTable(table, key))
        FM_FocalHost_schedule();
    if (xpp_focal_arrival_skips_scene()) {
        ++FM_XppFocal_arrivalSceneSkips;
        done();
        FM_XppGL_stockSkipped();
        FM_FocalHost_schedule();
        return 0;
    }
    if (!xpp_focal_stock_page_covered()) {
        if (xpp_focal_open) xpp_focal_native_handoff_begin();
        return submit(output, slot, done);
    }
    const unsigned int handoff = __atomic_load_n(&xpp_focal_native_scene.handoff, __ATOMIC_ACQUIRE);
    if (handoff != __atomic_load_n(&xpp_focal_native_scene.restored, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&xpp_focal_native_scene.in_flight, handoff, __ATOMIC_RELEASE);
        return submit(output, slot, xpp_focal_native_restore_done);
    }
    const FM_XppFocalMenuReply reply = xt20_ui_scene_reply;
    /* Focal owns the stock OSD window while it covers this page. Window
     * opacity blends it with the live image, so even a translucent menu
     * replaces the stock scene. */
    if ((reply && reply != xt20_rec_menu_scene_empty_reply) ||
        xt20_ui_scene_effect_active ||
        !xpp_focal_stock_scene_stable() ||
        !FM_XppGL_coverStock(output, 1)) {
        return submit(output, slot, done);
    }
    done();
    ++FM_XppFocal_stockMenuSkips;
    /* The omitted submit was also the stock request a busy GL job waits for. */
    FM_XppGL_stockSkipped();
    /* Stock has already changed its node. The omitted drawing would
     * normally wake the page follower from the VGLIB output callback. */
    FM_FocalHost_schedule();
    return 0;
}


void xpp_focal_entry_arm_q(void)
{
    __atomic_store_n(&xpp_focal_q_entry_cover, 1u, __ATOMIC_RELEASE);
}

void xpp_focal_entry_cancel(void)
{
    xpp_focal_entry_end();
    xpp_focal_entry_fn_table = 0;
}

void xpp_focal_entry_update(void)
{
    /* A physical hold can outlast the first-paint timeout. Keep the setup
     * cover armed until the pending Q route either enters or times out. */
    if (xpp_focal_entry_skip &&
        !(xpp_focal_pending && xpp_focal_pending_ms == XPP_FOCAL_PENDING_Q_MS) &&
        !xpp_focal_entry_skips_scene())
        xpp_focal_entry_end();
    if (!xpp_focal_entry_fn_current()) xpp_focal_entry_fn_table = 0;
}

int xpp_focal_entry_waits_fn(void)
{
    return xpp_focal_entry_skip && xpp_focal_entry_fn_table;
}
