#include "tap_navigation.h"
#include "scene_cover.h"
#include "confirmation.h"
#include "held_list.h"
#ifdef XPP_FOCAL_Q_SESSION
#include "q_session.h"
#endif
#include "iq_provider.h"
#include "film_editor_provider.h"
#include "stock_text.h"
#if XPP_FOCAL_HAS_MY_MENU
#include "xpp_menu_my_menu.h"
#endif
#include "xpp_menu_cursor.h"
#include "xt20_crumbs.h"
#include "fm_task_stack.h"
#include "fm_focal_host.h"
#include "fm_focal_host_frame.h"
#include "fm_focal_host_touch.h"
#include "focal_ui.h"
#include "focal_gesture.h"
#include "ListScreen.h"
#include "TitleBar.h"
#include "Image.h"
#include "KeyActionRow.h"
#include "Confirmation.h"
#include "focal_components.h"
#include "focal_q_menu.h"
#include "../input_profile.h"
#include "x70_menu.h"
#include "fm_features.h"
#include "fm_camera_state.h"
#include "focal_assets.h"
#include "focal_theme_assets.h"
#include "x70_glyphs.h"
#include "x70_icons.h"
#include "xpp_focal_body.h"
#include "xpp_focal_menu.h"
#include "root_menu.h"
#include "theme.h"
#ifdef FM_FOCAL_LOOK
#include "../fm_look.h"
#endif
#include "menu_arrangement.h"
#include "menu_state.h"
#include "xpp_gl.h"
#include "xpp_menu_layout.h"
#if !XPP_FOCAL_HAS_MY_MENU
#undef XPP_FOCAL_MY_MENU_ADD_TABLE
#define XPP_FOCAL_MY_MENU_ADD_TABLE (~0u)
#endif
#include "fm_hook.h"
#include "x70_lifetime.h"
#include "x70mod.h"
#include "sections.h"
#include "live_picker.h"
#include "banner.h"
#include "../../lib/stock-display/xpp/framing/include/fm_xpp_framing_live.h"
#include "../../recipe-qr-export/xpp/page.h"
#pragma weak FM_RecipeQr_visible
#pragma weak FM_RecipeQr_screen
#pragma weak FM_RecipeQr_close
#if XPP_FOCAL_HAS_TEXT_FIELDS
#include "focal_text_entry.h"
#include "fm_text_entry.h"
#endif
#include <string.h>

extern volatile unsigned char ui_mode;
/* The UI mode stock is switching to (ui_mode + 3), 0 when none. */
extern volatile unsigned char ui_mode_pending;
/* Stock's menu-open byte (lib/menu/xpp: menu_node +0x850). */
extern volatile unsigned char menu_open;

#include "menu_model.h"
extern void FM_XppFocal_qScreen(void);
/* The tone-curve mod's Q entry (weak: a card without it has no such tile)
 * and lib/menu's "is this entry the focused Q tile's" query, so the front
 * dial step below leaves that tile to its own filter. */
extern const struct xpp_menu_entry FM_ToneCurve_quick __attribute__((weak));
extern int xpp_menu_quick_selected(const struct xpp_menu_entry *entry);
extern void FM_XppMenu_changed(void);
/* lib/xpp-gl: a view-mode switch is programming the new panel. */
extern int FM_xpp_window_settling(void);
/* The last pass followed a running route's cursor move. */
static unsigned int xpp_focal_route_was_running;
/* Stock's position the page's own focus was last placed from. */
static unsigned int xpp_focal_route_key, xpp_focal_route_row, xpp_focal_route_listed;
/* A route-owned row's stock choices screen is under Focal's live picker: the
 * screen handed to the picker, until stock leaves it. */
static unsigned int xpp_focal_route_options;
static unsigned int xpp_focal_route_options_key;
static const void *xpp_focal_route_options_table;
/* Popping that screen: the keys are stock's until it is gone. */
static unsigned int xpp_focal_route_closing, xpp_focal_route_closing_since;
extern volatile unsigned int xpp_menu_injected_keys;
extern volatile unsigned int kernel_tick_count;
extern volatile unsigned short osd_current_screen;

struct FM_XppFocalProbe {
    unsigned int registered, opens, closes, active, error, focused;
    unsigned int key_events, last_key, last_phase, last_mode;
    unsigned int last_press_serial, last_press_key, last_press_phase;
    unsigned int last_release_serial, last_release_key, last_release_phase;
    unsigned int control_events, last_control_serial, last_control_key, last_control_phase;
    unsigned int last_control_consumed;
    unsigned int last_control_press_serial, last_control_press_key;
    unsigned int last_control_press_phase, last_control_press_consumed;
    unsigned int last_control_release_serial, last_control_release_key;
    unsigned int last_control_release_phase, last_control_release_consumed;
    unsigned int closed_consumed, sound_returns, step_open, root_steps;
    unsigned int language_id, key_results, last_consumed;
    unsigned int quick_menu_consumed, capture_passes, playback_passes;
    /* Option B: stock's menu open beneath the page. */
    unsigned int stock_opened, stock_closed_first;
    /* Times the page hid for a stock screen or came back from one. */
    unsigned int stock_screens, hidden;
    /* The last stock position the page showed: stock's key, row, the tab it maps to. */
    unsigned int syncs, sync_key, sync_row, sync_tab;
    /* Longest time (ms) stock's menu-open byte read 0 without the menu closing. */
    unsigned int closed_dip_ms;
    /* Timing (camera diagnosis of slow scrolling): passes of the page component,
     * the gaps between them (ms: last, longest, sum), stock-frame wakes and the
     * delay from a wake to the next pass (last, longest). */
    unsigned int passes, pass_gap_last, pass_gap_max, pass_gap_sum;
    unsigned int wakes, wake_delay_last, wake_delay_max;
    /* Keys passed to stock because no page frame was on the LCD yet. */
    unsigned int offscreen_keys;
    /* Stock's own confirmation dialogs opened from the page (stock nodes that
     * did not move): the shared window asked its question and the answer went
     * to stock's dialog. */
    unsigned int confirms;
    /* The display output's panel (FM_XPP_PANEL_*) and its changes since the
     * page opened. */
    unsigned int panel, panel_toasts;
    /* The dialog is up and the shared window asks for its answer. */
    unsigned int confirm_open;
    /* The runtime failure that closed the page, until a page opens again. For
     * tools only: FM_FocalHost_failed() says whether the runtime is failed,
     * and error is the menu preparation's. */
    unsigned int failure;
};

volatile struct FM_XppFocalProbe FM_XppFocal_probe;

int xpp_focal_input_ready(void)
{
    return FM_XppFocal_probe.registered && !FM_XppFocal_probe.error && !FM_FocalHost_failed();
}

static unsigned int xpp_focal_open_serial;
unsigned int xpp_focal_open;
static unsigned int xpp_focal_held_key;
/* When stock left its menu first (the page's close at stock_closed_first),
 * in ms: a stock Q screen opening within XPP_FOCAL_SWITCHING_MS of it gets
 * the page (see xpp_focal_q_can_enter); 0 when none is due. */
unsigned int xpp_focal_q_reopen_since;
/* Stock's menu has opened beneath this open of the page. */
unsigned int xpp_focal_stock_seen;
/* MENU passed on to stock; the page opens once stock's menu is open. */
unsigned int xpp_focal_pending;
static unsigned int xpp_focal_pending_since;
/* The key whose press started MENU's wait, until it is released: stock opens its
 * menu on the release of a held MENU/OK, after the press's wait is over. */
static unsigned int xpp_focal_pending_key;
/* How long this key's stock screen may take to appear: a held Q opens stock's
 * Q editor about a second later (graph run, focal-handoffs-01: the editor's
 * table 347 appears 9 x 20M instructions after the press, in SETUP_REC). */
unsigned int xpp_focal_pending_ms;
/* A key passed on to stock with the page open: follow stock's menu for a while. */
static unsigned int xpp_focal_watch, xpp_focal_watch_since;
enum { XPP_FOCAL_PENDING_MS = 1000, XPP_FOCAL_WATCH_MS = 3000,
       XPP_FOCAL_CLOSED_MS = 300, XPP_FOCAL_SWITCHING_MS = 3000,
       XPP_FOCAL_Q_HELD_MS = 300, XPP_FOCAL_TICK_MS = 10 /* kernel_tick_count */,
       /* A step after a shooting key: stock's Fn selector appears within a frame. */
       XPP_FOCAL_FN_POLL_MS = 150,
       /* How long the page waits for stock's selector to close after a key. */
       XPP_FOCAL_FN_CLOSING_MS = 1500 };
/* Stock's menu-open byte reads 0 since (ms). Moving stock's tab list onto or
 * off SET-UP switches the UI mode REC -> SETUP_REC and back, with the byte
 * reading 0 for up to about 1.5 s in the emulator (and a little after the
 * switch back). The page closes after XPP_FOCAL_CLOSED_MS without a switch, or
 * after XPP_FOCAL_SWITCHING_MS when stock switched modes meanwhile; closing the
 * menu from SET-UP is one such switch, so the page then follows late. */
static unsigned int xpp_focal_closing, xpp_focal_closing_since, xpp_focal_closing_switched;
static unsigned int xpp_focal_close_queued, xpp_focal_close_queued_ms;
/* The CLOSE walk still waits for stock's menu: its BACK is not sent yet. */
static unsigned int xpp_focal_close_unsent;
static unsigned int xpp_focal_tap_ok_ms;
enum { XPP_FOCAL_CLOSE_QUEUED_MS = 1000 };
/* Stock's menu position (target symbol menu_node): the current table, its key
 * (0 for the tab list, 46..51 for the tabs, a child table's key on a stock
 * screen of its own) and the cursor row. */
extern int FM_XppFocal_menuTabOfListRow(const void *list, unsigned int row);
extern int FM_XppFocal_menu_is_tab(const void *table, unsigned int tab);
/* Stock shows a screen of its own (a row's settings): the page hides. */
unsigned int xpp_focal_hidden;
/* The stock display output's panel (FM_XPP_PANEL_*). Stock names the view
 * mode in its "EVF ONLY"/"LCD ONLY" toast, drawn in the OSD window this page
 * owns; the page names its panel in the title bar instead. */
static unsigned int xpp_focal_panel;

/* Stock opened a confirmation or notice over the row Focal handed it: an OK
 * that leaves menu_node on the same table and key is stock's dialog, not a
 * child screen. The shared MenuConfirmation window answers for it over the
 * page (the dialog keeps stock's operation); once the answer is given the
 * page hides so stock runs the dialog and its own screens, and comes back
 * when stock moves, the menu closes, or BACK cancels it. */
static unsigned int xpp_focal_confirm;
static const void *xpp_focal_confirm_table;
static unsigned int xpp_focal_confirm_key;
/* The row stock's dialog opened from, named by its stock label; whether the
 * shared window has answered, and what the last frame showed of it (so the
 * page redraws when the window comes or goes). */
static unsigned int xpp_focal_confirm_asking;
struct Focal_Row xpp_focal_confirm_row;

static void clear_own_menu_ready(void);

/* Stock shows its Q menu: the page draws Q's tiles. */
unsigned int xpp_focal_q_mode;
static unsigned int xpp_focal_q_press_owned, xpp_focal_q_press_ms;
/* Stock shows EDIT/SAVE QUICK MENU: 1 slot grid (347), 2 function sheet (460). */
unsigned int xpp_focal_qedit_mode;
void xpp_focal_follow(void);
void xpp_focal_input_sound(void);
extern unsigned int FM_XppFocal_ownListId(void);
static int xpp_focal_film_editor_active(void)
{
    return Focalized_xt20FilmEditorActive && Focalized_xt20FilmEditorActive();
}

/* focalized-ui/xt20_tone_curve.c: the tone-curve mod's page over live view. */
extern int Focalized_xt20ToneCurveActive(void) __attribute__((weak));
extern void Focalized_xt20ToneCurveScreen(void) __attribute__((weak));
extern void Focalized_xt20ToneCurveReset(void) __attribute__((weak));
extern void Focalized_xt20ToneCurveMove(unsigned int item) __attribute__((weak));
extern void Focalized_xt20ToneCurveStep(int delta) __attribute__((weak));
extern void Focalized_xt20ToneCurveStepItem(unsigned int item, int delta) __attribute__((weak));
extern void Focalized_xt20ToneCurveApply(void) __attribute__((weak));
extern void Focalized_xt20ToneCurveBack(void) __attribute__((weak));

extern int Focalized_xt20ReceiveBySoundActive(void) __attribute__((weak));
extern void Focalized_xt20ReceiveBySoundScreen(void) __attribute__((weak));
extern int Focalized_xt20ReceiveBySoundKey(const struct Focal_Event *event) __attribute__((weak));
extern void Focalized_xt20ReceiveBySoundReset(void) __attribute__((weak));
extern void Focalized_xt20ReceiveBySoundPending(int menu_open, int shown) __attribute__((weak));

/* focal-editor/xpp/live.c: the recipe editor over live view. */
extern int FM_FocalEditorLive_active(void) __attribute__((weak));
extern void FM_FocalEditorLive_close(int keep) __attribute__((weak));
extern int FM_FocalEditorLive_closed(void) __attribute__((weak));
extern void FM_FocalEditorLive_shoot(void) __attribute__((weak));
extern void FM_FocalEditorLive_pending(int menu, int shown) __attribute__((weak));
extern void FM_FocalEditorLive_root(int height) __attribute__((weak));
extern int FM_FocalEditorLive_key(unsigned int key, unsigned int phase) __attribute__((weak));
extern int FM_FocalEditorLive_photos(void) __attribute__((weak));
extern int FM_FocalEditorLive_takePlay(void) __attribute__((weak));
extern void FM_FocalEditorLive_dropPlay(void) __attribute__((weak));
extern int FM_FocalEditorLive_takeShoot(void) __attribute__((weak));

static int recipe_editor_active(void)
{
    return FM_FocalEditorLive_active && FM_FocalEditorLive_active();
}

/* PLAY in the recipe editor. Stock never finishes its change to playback when the recipe is set during it, so
 * the key waits until the editor has closed and then goes to stock as a key of the mod's. */
enum { EDITOR_PLAY_MS = 3000, EDITOR_CLOSE_MS = 8000 };
/* EDITOR_SHOOT_*: the same for a recipe chosen with OK, with the keys that close stock's menu. */
static enum { EDITOR_PLAY_NONE, EDITOR_PLAY_CLOSING, EDITOR_PLAY_POSTED, EDITOR_SHOOT_CLOSING, EDITOR_SHOOT_POSTED } editor_play;
static unsigned int editor_play_since;

/* What the editor never takes: stock's own events (0x4000 and up; its change of mode is one), the power switch, and
 * what picks the panel. */
static int recipe_editor_leaves(unsigned int key)
{
    switch (key) {
    case XPP_KEY_POWER:
#ifdef XPP_KEY_VIEW_MODE
    case XPP_KEY_VIEW_MODE:
#endif
#ifdef XPP_KEY_EYE_SENSOR
    case XPP_KEY_EYE_SENSOR: case XPP_KEY_EYE_SENSOR_RELEASE:
#endif
        return 1;
    default: return key >= 0x4000u;
    }
}

/* The editor closes and keeps its edit, then stock gets PLAY. */
static void editor_play_begin(void)
{
    FM_FocalEditorLive_close(1);
    editor_play = EDITOR_PLAY_CLOSING;
    editor_play_since = FM_FocalHost_timestampMs();
    FM_FocalHost_schedule();
    FM_FocalHost_redraw();
}

static void editor_play_step(void)
{
    if (!editor_play && FM_FocalEditorLive_takeShoot && FM_FocalEditorLive_takeShoot()) {
        editor_play = EDITOR_SHOOT_CLOSING;
        editor_play_since = FM_FocalHost_timestampMs();
        FM_FocalHost_redraw();
    }
    if (editor_play == EDITOR_SHOOT_CLOSING && FM_FocalEditorLive_closed()) {
        editor_play = EDITOR_SHOOT_POSTED;
        editor_play_since = FM_FocalHost_timestampMs();
        xpp_focal_close_stock();
    } else if ((editor_play == EDITOR_SHOOT_CLOSING && FM_FocalHost_timestampMs() - editor_play_since > EDITOR_CLOSE_MS) ||
               (editor_play == EDITOR_SHOOT_POSTED && FM_FocalHost_timestampMs() - editor_play_since > EDITOR_PLAY_MS)) {
        editor_play = EDITOR_PLAY_NONE;             /* stock stayed: the menu under the editor is back */
        FM_FocalHost_redraw();
    }
    if (!editor_play && recipe_editor_active() && FM_FocalEditorLive_takePlay && FM_FocalEditorLive_takePlay()) editor_play_begin();
    if (editor_play == EDITOR_PLAY_CLOSING && FM_FocalEditorLive_closed()) {
        FM_XppGL_preparePlayback();
        if (xpp_menu_post_key(XPP_KEY_K_PLAY) == 0) {
            editor_play = EDITOR_PLAY_POSTED;
            editor_play_since = FM_FocalHost_timestampMs();
        } else FM_XppGL_cancelPlayback();
    } else if (editor_play == EDITOR_PLAY_CLOSING && FM_FocalHost_timestampMs() - editor_play_since > EDITOR_CLOSE_MS) {
        editor_play = EDITOR_PLAY_NONE;
        FM_FocalEditorLive_dropPlay();
        FM_FocalHost_redraw();
    } else if (editor_play == EDITOR_PLAY_POSTED && FM_FocalHost_timestampMs() - editor_play_since > EDITOR_PLAY_MS) {
        editor_play = EDITOR_PLAY_NONE;             /* stock stayed: the menu under the editor is back */
        FM_FocalEditorLive_dropPlay();
        FM_XppGL_cancelPlayback();
        FM_FocalHost_redraw();
    }
    if (editor_play) FM_FocalHost_schedule();
}

static int receive_by_sound_active(void)
{
    return Focalized_xt20ReceiveBySoundActive && Focalized_xt20ReceiveBySoundActive();
}

static int xpp_focal_tone_curve_active(void)
{
    return Focalized_xt20ToneCurveActive && Focalized_xt20ToneCurveActive();
}

extern unsigned int FM_XppFocal_ownListCount(void);
extern unsigned int FM_XppFocal_ownListStep(unsigned int row, int step);
extern int FM_XppFocal_ownListApply(unsigned int row);
extern int FM_XppFocal_ownListKeepOnExit(unsigned int row);
extern void FM_XppFocal_menuOwnOptionOpen(unsigned int key, unsigned int rows, unsigned int row);
extern void FM_XppFocal_menuPickedOptionClosed(void);
extern void FM_XppFocal_menuOwnOptionFocus(unsigned int row);
extern int FM_XppFocal_menuOwnOption(void);
extern unsigned int FM_XppFocal_menuOwnOptionRow(void);
extern void FM_XppFocal_menuOwnOptionClose(void);
void xpp_focal_own_option_close(void);
void xpp_focal_own_option_choose(unsigned int row);
void xpp_focal_own_activate(void);
void xpp_focal_own_section_activate(void);
int xpp_focal_page_choice(unsigned int row);
void xpp_focal_own_section_back(void);
void xpp_focal_steer_tab(void);
/* Focal owns navigation (X70 model): stock is at its top level (tab list or a
 * tab) and Focal's own focus was placed from it once. Cleared while stock
 * shows anything else (a section, a value list, a screen of its own), and
 * placed again from stock's row when it returns. */
unsigned int xpp_focal_own_ready;

void xpp_focal_open_confirmation_from_node(void)
{
    if (xpp_focal_native_dialog() || !menu_open) return;
    xpp_focal_confirm = 1;
    xpp_focal_confirm_table = menu_node.table;
    xpp_focal_confirm_key = menu_node.key;
    xpp_focal_confirm_prepare(xpp_focal_confirm_table, menu_node.row, clear_own_menu_ready);
    ++FM_XppFocal_probe.confirms;
}
static void clear_own_menu_ready(void) { xpp_focal_own_ready = 0; }

static void clear_confirmation(void)
{
    xpp_focal_confirm = 0;
    xpp_focal_confirm_reset();
}

#if XPP_FOCAL_HAS_TEXT_FIELDS
static struct Focal_TextEntryOverlay text_entry_overlay;

static int xpp_focal_text_entry_presenting(void)
{
    return xpp_focal_open != 0 && !FM_XppFocal_probe.error;
}

static void xpp_focal_close_text_entry(void)
{
    FM_TextEntry_cancel();
    memset(&text_entry_overlay, 0, sizeof text_entry_overlay);
}
#endif

static const void *xpp_focal_last_sync_table;
static unsigned int xpp_focal_last_sync_key, xpp_focal_last_sync_seen;
/* The stock screen the listed rows' states were read under. */
static unsigned int xpp_focal_states_screen;
/* The appearance mod's adjustment of the immutable X-T20 theme (theme.h), refreshed each frame. */
void (*Focalized_themeAdjust)(struct Focal_Theme *, const struct Focal_Theme *);
#ifdef FM_FOCAL_LOOK
const struct Focal_Theme *FM_Look_base(void) { return &xpp_focal_theme; }
#else
static struct Focal_Theme xpp_focal_adjusted_theme;
#endif

/* Settings the page edits itself: the Image Quality setting index of a menu row's
 * property (xt20_image_quality.c), or -1. Other rows show their values only, until
 * the stock menu runs underneath (option B). */

static int xpp_focal_edited_setting(unsigned int property)
{
    return Focalized_xt20ImageQualitySetting(property);
}

static void xpp_focal_publish_focus(void)
{
    if (xpp_focal_q_mode) FM_XppFocal_probe.focused = Focalized_qFocused();
    else if (xpp_focal_qedit_mode) FM_XppFocal_probe.focused = FM_XppFocal_qEditFocus();
    else FM_XppFocal_probe.focused = FM_XppFocal_menuFocus();
}

static int xpp_focal_is_left(unsigned int key)
{
#ifdef XPP_MENU_STICK_EVENTS
    if (key == XPP_MENU_STICK_LEFT) return 1;
#endif
    return key == XPP_KEY_LEFT;
}

static int xpp_focal_is_right(unsigned int key)
{
#ifdef XPP_MENU_STICK_EVENTS
    if (key == XPP_MENU_STICK_RIGHT) return 1;
#endif
    return key == XPP_KEY_RIGHT;
}

static int xpp_focal_is_activate(unsigned int key)
{
#ifdef XPP_MENU_STICK_EVENTS
    if (key == XPP_MENU_STICK_PUSH) return 1;
#endif
    return key == XPP_KEY_EXE_M;
}

static int xpp_focal_is_vertical_repeat_key(unsigned int key, unsigned char *dir)
{
    if (key == XPP_KEY_UP) { *dir = FOCAL_UP; return 1; }
    if (key == XPP_KEY_DOWN) { *dir = FOCAL_DOWN; return 1; }
#ifdef XPP_MENU_STICK_EVENTS
    if (key == XPP_MENU_STICK_UP) { *dir = FOCAL_UP; return 1; }
    if (key == XPP_MENU_STICK_DOWN) { *dir = FOCAL_DOWN; return 1; }
#endif
    return 0;
}

/* Held vertical navigation repeat: kick in sooner than stock's 500 ms delay
 * and step faster than stock's 100 ms repeat, paced to presented frames so
 * slow pages never queue a backlog. Stock's own REPEAT events (500 ms then
 * every 100 ms while the button is physically held) serve as a heartbeat so a
 * lost RELEASE stops repeating instead of scrolling indefinitely. */
enum {
    XPP_FOCAL_REPEAT_INITIAL_MS = 280,
    XPP_FOCAL_REPEAT_PERIOD_MS = 85,
    XPP_FOCAL_REPEAT_WAIT_MS = 250,
    XPP_FOCAL_REPEAT_POLL_MS = 20,
    XPP_FOCAL_REPEAT_ALIVE_MS = 750,
};
static struct x70_timer xpp_focal_repeat_timer;
static volatile unsigned int xpp_focal_repeat_timer_armed;
static volatile unsigned int xpp_focal_repeat_key;
static volatile unsigned char xpp_focal_repeat_dir;
static volatile unsigned int xpp_focal_repeat_due_ms;
static volatile unsigned int xpp_focal_repeat_alive_ms;
static unsigned int xpp_focal_repeat_pending_key;
static unsigned char xpp_focal_repeat_pending_dir;
static unsigned int xpp_focal_repeat_pending_ms;
static volatile FM_FocalMark xpp_focal_step_mark;
static volatile unsigned int xpp_focal_step_ms;
static volatile unsigned int xpp_focal_step_pending;

static void xpp_focal_repeat_timer_fire(void)
{
    __atomic_store_n(&xpp_focal_repeat_timer_armed, 0u, __ATOMIC_RELEASE);
    FM_FocalHost_schedule();
}

static void xpp_focal_repeat_disarm(void)
{
    if (__atomic_exchange_n(&xpp_focal_repeat_timer_armed, 0u, __ATOMIC_ACQ_REL))
        (void)x70_timer_stop(&xpp_focal_repeat_timer);
}

static void xpp_focal_repeat_stop(void)
{
    __atomic_store_n(&xpp_focal_repeat_key, 0u, __ATOMIC_RELEASE);
    xpp_focal_repeat_disarm();
}

static void xpp_focal_repeat_arm(unsigned int ms)
{
    xpp_focal_repeat_disarm();
    __atomic_store_n(&xpp_focal_repeat_timer_armed, 1u, __ATOMIC_RELEASE);
    if (x70_timer_start(&xpp_focal_repeat_timer, X70_TIMER_ONESHOT, ms ? ms : 1u,
                        xpp_focal_repeat_timer_fire))
        __atomic_store_n(&xpp_focal_repeat_timer_armed, 0u, __ATOMIC_RELEASE);
}

static void xpp_focal_repeat_start(unsigned int key, unsigned char dir, unsigned int now)
{
    xpp_focal_repeat_dir = dir;
    xpp_focal_repeat_due_ms = now + XPP_FOCAL_REPEAT_INITIAL_MS;
    __atomic_store_n(&xpp_focal_repeat_alive_ms, now, __ATOMIC_RELEASE);
    __atomic_store_n(&xpp_focal_repeat_key, key, __ATOMIC_RELEASE);
    xpp_focal_repeat_arm(XPP_FOCAL_REPEAT_INITIAL_MS);
}

static void xpp_focal_step_record(FM_FocalMark before, unsigned int now)
{
    const FM_FocalMark after = FM_FocalHost_requestedMark();
    if (after != before) {
        xpp_focal_step_mark = after;
        xpp_focal_step_ms = now;
        xpp_focal_step_pending = 1;
    }
}

static int xpp_focal_step_ready(unsigned int now)
{
    if (!xpp_focal_step_pending) return 1;
    if (FM_FocalHost_presentedSince(xpp_focal_step_mark) ||
        now - xpp_focal_step_ms >= XPP_FOCAL_REPEAT_WAIT_MS) {
        xpp_focal_step_pending = 0;
        return 1;
    }
    return 0;
}

static int xpp_focal_is_control(unsigned int key)
{
    switch (key) {
    case XPP_KEY_EXE_M:
    case XPP_KEY_UP:
    case XPP_KEY_DOWN:
    case XPP_KEY_LEFT:
    case XPP_KEY_RIGHT:
#ifdef XPP_MENU_STICK_EVENTS
    case XPP_MENU_STICK_UP:
    case XPP_MENU_STICK_DOWN:
    case XPP_MENU_STICK_LEFT:
    case XPP_MENU_STICK_RIGHT:
    case XPP_MENU_STICK_PUSH:
#endif
    case XPP_KEY_S1:
    case XPP_KEY_DISP_B:
    case XPP_KEY_K_PLAY:
    case XPP_KEY_CMD_PUSH:
    case XPP_KEY_CMD_LEFT:
    case XPP_KEY_CMD_RIGHT:
    case XPP_KEY_K_Q:
    case XPP_KEY_CMD2_L:
    case XPP_KEY_CMD2_R:
    case XPP_KEY_CMD2_PUSH:
        return 1;
    default:
        return 0;
    }
}

/* Following stock (a key passed on, the page opening or hidden for a stock
 * screen, or stock's menu byte reading closed):
 * step again on each stock frame rather than continuously, which would keep
 * stock's UI task from moving its menu. */
struct xpp_focal_wake_record { unsigned int unused; };
/* Registered once per follow: Focal_work makes its work due at once, so
 * registering it on every pass would step and lay out continuously. */
static unsigned int xpp_focal_wake_registered;
static unsigned int xpp_focal_last_pass_ms, xpp_focal_wake_ms;
static int xpp_focal_editor_needs_cover(void)
{
    return xpp_focal_qedit_mode && FM_XppFocal_qEditNeedsCover();
}

static int xpp_focal_wake(void *record)
{
    (void)record;
    ++FM_XppFocal_probe.wakes;
    if (!xpp_focal_wake_ms) xpp_focal_wake_ms = (unsigned int)Focal_nowMs() | 1u;
    if (!xpp_focal_watch && !xpp_focal_closing && !xpp_focal_hidden && !xpp_focal_editor_needs_cover() &&
        xpp_focal_tap.kind == XPP_FOCAL_TAP_NONE) {
        xpp_focal_wake_registered = 0;
        return 0;
    }
    FM_FocalHost_schedule();
    return 1;
}

/* ---- The live picker (X70 model) ---------------------------------------
 *
 * FILM SIMULATION and WHITE BALANCE are chosen the way stock's own selectors
 * show them: stock's strip chips and card text over the live image. The page
 * is translucent while the wheel is up (the window composes it over the live
 * view, as stock's OSD does). The shift grid uses the same live plane. */
static unsigned int xpp_focal_live_serial = 1;
/* The page is leaving with stock's Fn selector: nothing is drawn until
 * stock's own screen is gone, so the I.Q. page never shows in between. */
unsigned int xpp_focal_fn_closing;
static unsigned int xpp_focal_fn_closing_since;

/* Stock's own Fn selector closes on one BACK, and the page closes as soon as
 * stock's menu does. The BACK is injected: stock routes it as the camera's
 * own (menu_open holds it in the Fn selector's state), while stock's screen
 * itself keeps being submitted, as its key handling waits for that. */
void FM_XppFocal_closeFnPicker(void)
{
    if (xpp_focal_fn_closing) return;
    xpp_focal_fn_closing = 1;
    /* LCD keeps drawing the selector, so closing it does not stale its base. */
    if (FM_xpp_window_panel() == FM_XPP_PANEL_EVF) FM_XppGL_stockHandoffReturned();
    xpp_focal_native_handoff_begin();
    xpp_focal_fn_closing_since = FM_FocalHost_timestampMs();
    (void)xpp_menu_post_key(XPP_KEY_DISP_B);
    FM_FocalHost_redraw();
}

/* Leaving a picker a route owned: stock's choices screen for the row is still
 * under it, so pop that too and let the page follow stock back to the row. */
static void xpp_focal_route_options_close(void)
{
    if (!xpp_focal_route_options || xpp_focal_route_closing) return;
    xpp_focal_route_options = 0;
    xpp_focal_route_closing = 1;
    xpp_focal_route_closing_since = FM_FocalHost_timestampMs();
    xpp_focal_native_handoff_begin();
    (void)xpp_menu_post_key(XPP_KEY_DISP_B);
    FM_FocalHost_redraw();
}

static void xpp_focal_live_redraw(void)
{
    xpp_focal_input_sound();
    FM_FocalHost_redraw();
}

static void xpp_focal_live_focus(unsigned int index)
{
    if (index != Focalized_xt20ImageQualityIndex() &&
        Focalized_xt20ImageQualityFocus(index)) FM_FocalHost_redraw();
}

/* Applying or leaving the picker also leaves stock's Fn selector when that
 * opened it: the keys and the page's taps take the same path. */
static void xpp_focal_live_apply(void)
{
    const int fn = Focalized_xt20ImageQualityFn();
    if (Focalized_xt20ImageQualityActivate(0) > 0) xpp_focal_live_redraw();
    if (fn) FM_XppFocal_closeFnPicker();
    else xpp_focal_route_options_close();
}

static void xpp_focal_live_open_shift(void)
{
    if (Focalized_xt20KelvinOpen(Focalized_xt20ImageQualityIndex()) ||
        FM_XppFocal_liveHandOff(Focalized_xt20ImageQualityIndex())) return;
    if (Focalized_xt20ImageQualityShiftOpen()) {
        xpp_focal_live_redraw();
    }
}

/* Stock owns the screen that measures a custom white balance. */
int FM_XppFocal_liveHandOff(unsigned int index)
{
    unsigned int raw, tab, row;
    const void *table = Focalized_xt20ImageQualityStockOptionIndex(index, &raw);
    if (!table) return 0;
    Focalized_xt20ImageQualityRestorePreview();
    tab = FM_XppFocal_menuTab();
    row = FM_XppFocal_menuFocus();
    FM_XppFocal_menuResolveNative(&tab, &row);
    xpp_focal_tap_start_open(tab, row);
    if (xpp_focal_tap.kind != XPP_FOCAL_TAP_OPEN) return 0;
    xpp_focal_tap.live_option_table = table;
    xpp_focal_tap.live_option_raw = raw;
    return 1;
}

static void xpp_focal_live_back(void)
{
    const int fn = Focalized_xt20ImageQualityFn();
    if (Focalized_xt20ImageQualityShiftActive()) {
        if (Focalized_xt20ImageQualityShiftClose()) {
            ++xpp_focal_live_serial;
            FM_FocalHost_redraw();
        }
        return;
    }
    if (Focalized_xt20ImageQualityBack()) FM_FocalHost_redraw();
    if (fn) FM_XppFocal_closeFnPicker();
    else xpp_focal_route_options_close();
}

static void xpp_focal_live_option(const void *context, uint32_t index,
                             struct Focal_PickerOption *out)
{
    (void)context;
    (void)Focalized_xt20ImageQualityOption(index, out);
}

static void xpp_focal_live_artwork(const void *context, uint32_t index,
                              struct Focal_PickerOption *out)
{
    (void)context;
    Focalized_xt20ImageQualityArtwork(index, out);
}

static uint32_t xpp_focal_live_key(const void *context, uint32_t index)
{
    (void)context;
    return index;
}

static int xpp_focal_live_allowed(const void *context, uint32_t index)
{
    (void)context;
    return Focalized_xt20ImageQualityAllowed(index);
}

static const struct Focal_LivePickerSource xpp_focal_live_source = {
    .option = xpp_focal_live_option,
    .visual = xpp_focal_live_artwork,
    .key = xpp_focal_live_key,
    .allowed = xpp_focal_live_allowed,
};

static void xpp_focal_live_focused(void *context, unsigned int index)
{
    (void)context;
    if (Focalized_xt20NativeFn()) {
        if (!Focalized_xt20NativeFnLutFocus(index) &&
            index != Focalized_xt20ImageQualityIndex() && xpp_focal_tap.kind == XPP_FOCAL_TAP_NONE)
            xpp_focal_tap_start(XPP_FOCAL_TAP_FN_FOCUS, index);
        return;
    }
    xpp_focal_live_focus(index);
}

static void xpp_focal_live_selected(void *context, unsigned int index)
{
    (void)context;
    if (Focalized_xt20NativeFn()) {
        if (Focalized_xt20NativeFnLutFocus(index))
            (void)Focalized_xt20ImageQualityOpenLut(index);
        else
            xpp_focal_tap_start(XPP_FOCAL_TAP_OPTION, index);
        return;
    }
    xpp_focal_live_focus(index);
    if (Focalized_xt20ImageQualityKind() == 1u) xpp_focal_live_open_shift();
    else xpp_focal_live_apply();
}

static void xpp_focal_live_hint_selected(void *context, unsigned int index)
{
    (void)context;
    if (index == 0) xpp_focal_live_apply();
    else if (index == 1) xpp_focal_live_open_shift();
}

static void xpp_focal_live_opened(void *context, unsigned int index)
{
    (void)context;
    if (Focalized_xt20NativeFn()) {
        if (Focalized_xt20NativeFnLutFocus(index))
            (void)Focalized_xt20ImageQualityOpenLut(index);
        else
            xpp_focal_tap_start(XPP_FOCAL_TAP_FN_OPEN, index);
        return;
    }
    xpp_focal_live_focus(index);
    xpp_focal_live_open_shift();
}

static void xpp_focal_live_back_tapped(void *context)
{
    (void)context;
    if (Focalized_xt20NativeFn()) {
        xpp_focal_tap_start(XPP_FOCAL_TAP_BACK, XPP_KEY_DISP_B);
        return;
    }
    xpp_focal_live_back();
}

static const struct Focal_LivePickerDelegate xpp_focal_live_delegate = {
    .focused = xpp_focal_live_focused,
    .selected = xpp_focal_live_selected,
    .hint_selected = xpp_focal_live_hint_selected,
    .opened = xpp_focal_live_opened,
    .back = xpp_focal_live_back_tapped,
};

static void xpp_focal_shift_hint_selected(void *context, unsigned int index)
{
    (void)context;
    (void)index;
    if (Focalized_xt20ImageQualityShiftApply()) xpp_focal_live_redraw();
}

static const struct Focal_KeyActionRowDelegate xpp_focal_shift_delegate = {
    .selected = xpp_focal_shift_hint_selected,
};

static void xpp_focal_live_title(struct Focal_Text *out)
{
    char text[FOCAL_TEXT_BYTES];
    if (Focalized_xt20ImageQualityTitle(text, sizeof text)) Focal_textSet(out, text);
}

static void xpp_focal_live_axes_caption(struct Focal_Text *out)
{
    char text[FOCAL_TEXT_BYTES];
    if (Focalized_xt20ImageQualityCaption(text, sizeof text)) Focal_textSet(out, text);
}

static void xpp_focal_live_shift_screen(const struct Focal_PickerOption *option)
{
    struct Focal_Text caption = {0};
    struct Focal_Row title_row = {0};
    const struct Focal_FooterHint hint = {
        .glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "SET"};
    int values[2];
    Focalized_xt20ImageQualityShiftValues(values);
    xpp_focal_live_axes_caption(&caption);
    Focal_textSet(&title_row.label, "WB SHIFT");
    FOCAL_SHIFT_GRID(
        .content = {
            .title = title_row,
            .mode_artwork = {.id = option->artwork,
                             .width = option->artwork_width,
                             .height = option->artwork_height},
            .caption = caption,
            .hint = hint,
            .artwork = XPP_WB_SHIFT_MAP_ART,
            .values = {values[0], values[1]},
            .minimum = XPP_FOCAL_WB_SHIFT_MIN, .maximum = XPP_FOCAL_WB_SHIFT_MAX,
        },
        .delegate = &xpp_focal_shift_delegate,
    );
}

static void xpp_focal_live_wheel(const struct Focal_PickerOption *option)
{
    static const struct Focal_FooterHint white_balance_hints[2] = {
        {.glyph_role = FOCAL_FOOTER_GLYPH_LEFT, .text = "SET"},
        {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "SHIFT"},
    };
    struct Focal_Text title = {0};
    const unsigned int count = Focalized_xt20ImageQualityCount();
    const unsigned int index = Focalized_xt20ImageQualityIndex();
    const unsigned int white_balance = Focalized_xt20ImageQualityKind() == 1u;
    struct Focal_FocusRequest focus = {.index = index, .serial = xpp_focal_live_serial};
    xpp_focal_live_title(&title);
    FOCAL_LIVE_PICKER(
        .id = FOCAL_ID("xt20-live-picker").id,
        .source = &xpp_focal_live_source,
        .delegate = &xpp_focal_live_delegate,
        .count = count,
        .current = (int)Focalized_xt20ImageQualityCurrent(),
        .focus = focus,
        .title = title,
        .name = option->name,
        .description = option->description,
        .hints = white_balance_hints,
        .hint_count = white_balance ? 2u : 0u,
        .opens = option->opens,
        .accent = FOCAL_ACCENT_RED,
        .contrast_checkmark = 1,
        .recessed = 1,
    );
}

/* The wheel or grid over the page; 1 when this is the live picker's page. */
static int xpp_focal_live_picker(void)
{
    struct Focal_PickerOption option = {0};
    if (Focalized_xt20ImageQualityPageIndex() == 0) return 0;
    if (Focalized_xt20ImageQualityLutEditor() || Focalized_xt20KelvinEditor()) return 1;
    (void)Focalized_xt20ImageQualityOption(Focalized_xt20ImageQualityIndex(), &option);
    if (Focalized_xt20ImageQualityShiftActive()) xpp_focal_live_shift_screen(&option);
    else xpp_focal_live_wheel(&option);
    return 1;
}

/* The pages drawn over the live image. A display adjustment's slider shows it
 * too: the panel preview follows the step, as stock's own screen there does. */
static int xpp_focal_live_translucent(void)
{
    return Focalized_xt20ImageQualityPageIndex() != 0 || xpp_focal_fn_closing ||
        xpp_focal_tone_curve_active() || xpp_focal_film_editor_active() || receive_by_sound_active() ||
        recipe_editor_active() || editor_play >= EDITOR_SHOOT_CLOSING ||
        xpp_focal_q_mode || xpp_focal_qedit_mode || FM_XppFocal_sliderLivePreview();
}

extern int FM_XppFraming_liveSurround(const struct FM_XppFramingAspect *picked, int width, int height,
                                     struct FM_XppFramingRect areas[4])
    __attribute__((weak));

/* The catalog's selectable proportions (lib/shape-state), by picker row. */
extern struct FM_XppFramingAspect shape_aspect_ratio_at(unsigned int index, int enabled_only)
    __attribute__((weak));

/* Focal owns the OSD window while these pages are displayed. Put the crop
 * surround in its display list below the live controls. */
void FM_XppFocal_liveSurround(uint32_t focus)
{
    if (!FM_XppFraming_liveSurround) return;
    struct FM_XppFramingRect areas[4];
    const int evf = FM_xpp_window_panel() == FM_XPP_PANEL_EVF;
    const float scale = evf ? (float)XPP_GL_EVF_LOGICAL_HEIGHT / XPP_GL_LCD_HEIGHT : 1.0f;
    const int width = evf ? XPP_GL_EVF_LOGICAL_WIDTH * XPP_GL_LCD_HEIGHT / XPP_GL_EVF_LOGICAL_HEIGHT :
        XPP_GL_LCD_WIDTH;
    struct FM_XppFramingAspect picked;
    const int picks = focus != ~0u && shape_aspect_ratio_at;
    if (picks) picked = shape_aspect_ratio_at(focus, 1);
    const int style = FM_XppFraming_liveSurround(picks ? &picked : 0, width, XPP_GL_LCD_HEIGHT, areas);
    if (!style) return;

    static const Clay_Color colors[] = {{0, 0, 0, 255}, {0, 0, 0, 128}, {255, 255, 255, 255}};
    Clay_ElementDeclaration rectangle = {
        .layout = {.sizing = {CLAY_SIZING_FIXED(0), CLAY_SIZING_FIXED(0)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = -1},
        .backgroundColor = colors[style - 1],
    };
    const uint32_t group = FOCAL_ID("aspect-surround").id;
    for (unsigned int i = 0; i < 4; ++i) {
        const struct FM_XppFramingRect *area = &areas[i];
        if (area->width <= 0 || area->height <= 0) continue;
        rectangle.layout.sizing.width = CLAY_SIZING_FIXED(area->width * scale);
        rectangle.layout.sizing.height = CLAY_SIZING_FIXED(area->height * scale);
        rectangle.floating.offset = (Clay_Vector2){area->left * scale, area->top * scale};
        Clay__OpenElementWithId((Clay_ElementId){.id = Focal_childID(group, i)});
        Clay__ConfigureOpenElementPtr(&rectangle);
        Clay__CloseElement();
    }
}

/* The optional report mod owns its archive transaction and its existing QR bitmap. */
extern int FM_ReportFocalActive(void) __attribute__((weak));
extern int FM_ReportFocalInputOwned(void) __attribute__((weak));
extern void FM_ReportFocalClose(void) __attribute__((weak));
extern void FM_ReportFocalStatus(char *, unsigned int) __attribute__((weak));
extern const uint32_t *FM_ReportFocalQr(unsigned int *, unsigned int *)
    __attribute__((weak));

void FM_XppFocal_reportChanged(void)
{
    FM_FocalHost_redraw();
}

static void xpp_focal_report_back(void *context, unsigned int index)
{
    (void)context;
    (void)index;
    FM_ReportFocalClose();
}

static void xpp_focal_report_screen(void)
{
    static const struct Focal_FooterHint back = {
        .glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "EXIT",
    };
    static const struct Focal_KeyActionRowDelegate delegate = {.selected = xpp_focal_report_back};
    const struct Focal_Theme *theme = Focal_theme();
    struct Focal_TitleBarProps title = {.accent = FOCAL_ACCENT_BLUE};
    char *status = Focal_layoutText(80);
    unsigned int side, revision;
    const uint32_t *pixels = FM_ReportFocalQr(&side, &revision);
    /* Keep an integral number of screen pixels per QR module, including the margin. */
    const unsigned int qr_extent = side ? side * (288u / side) : 0u;
    Focal_textSet(&title.title, "BUG REPORT");

    CLAY(FOCAL_ID("xt20-report"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .backgroundColor = theme->background,
    }) {
        Focal_TitleBar(title);
        CLAY(FOCAL_ID("xt20-report-body"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM,
                       .childGap = theme->group.group_gap,
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        }) {
            if (status) {
                FM_ReportFocalStatus(status, 80);
                CLAY_TEXT(Focal_text(status, (unsigned int)strlen(status)),
                    CLAY_TEXT_CONFIG({.fontSize = theme->text_size,
                                      .textColor = theme->text}));
            }
            if (pixels) CLAY(FOCAL_ID("xt20-report-qr"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(qr_extent), CLAY_SIZING_FIXED(qr_extent)}},
            }) {
                const struct Focal_LayerGLImage bitmap = {
                    .pixels = pixels, .width = side, .height = side, .pitch = side, .revision = revision,
                };
                Focal_Image(FOCAL_ID("xt20-report-qr-bitmap"), &bitmap);
            }
        }
        FOCAL_KEY_ACTION_ROW(.hints = &back, .count = 1,
            .placement = FOCAL_KEY_ACTION_FOOTER, .anchor = FOCAL_ID("xt20-report").id,
            .delegate = &delegate);
    }
}

enum xpp_focal_view xpp_focal_view(void)
{
    if (FM_RecipeQr_visible && FM_RecipeQr_visible()) return XPP_FOCAL_VIEW_RECIPE_QR;
    if (FM_ReportFocalActive && FM_ReportFocalActive()) return XPP_FOCAL_VIEW_REPORT;
    if (xpp_focal_q_mode) return XPP_FOCAL_VIEW_Q;
    if (xpp_focal_qedit_mode) return XPP_FOCAL_VIEW_Q_EDIT;
    if (xpp_focal_fn_closing) return XPP_FOCAL_VIEW_STOCK;
    if (recipe_editor_active() || editor_play) return XPP_FOCAL_VIEW_RECIPE_EDITOR;
    if (xpp_focal_film_editor_active()) return XPP_FOCAL_VIEW_FILM_EDITOR;
    if (xpp_focal_tone_curve_active()) return XPP_FOCAL_VIEW_TONE_CURVE;
    if (receive_by_sound_active()) return XPP_FOCAL_VIEW_RECEIVE;
    if (Focalized_xt20ImageQualityPageIndex() && !Focalized_xt20ImageQualityTreeActive())
        return XPP_FOCAL_VIEW_LIVE_PICKER;
    return xpp_focal_menu_view();
}


static void xpp_focal_screen__crumbed(const void *opaque)
{
    (void)opaque;
    unsigned int now = (unsigned int)Focal_nowMs();
    volatile struct FM_XppFocalProbe *probe = &FM_XppFocal_probe;
    if (probe->passes) {
        unsigned int gap = now - xpp_focal_last_pass_ms;
        probe->pass_gap_last = gap;
        if (gap > probe->pass_gap_max) probe->pass_gap_max = gap;
        probe->pass_gap_sum += gap;
    }
    ++probe->passes;
    xpp_focal_last_pass_ms = now;
    if (xpp_focal_wake_ms) {
        unsigned int delay = now - xpp_focal_wake_ms;
        probe->wake_delay_last = delay;
        if (delay > probe->wake_delay_max) probe->wake_delay_max = delay;
        xpp_focal_wake_ms = 0;
    }
    FOCAL_COMPONENT(Focalized_XT20Screen) {
        struct xpp_focal_wake_record *wake = FOCAL_STATE(struct xpp_focal_wake_record);
        if ((xpp_focal_watch || xpp_focal_closing || xpp_focal_hidden || xpp_focal_editor_needs_cover() ||
             xpp_focal_tap.kind != XPP_FOCAL_TAP_NONE) &&
            !xpp_focal_wake_registered) {
            xpp_focal_wake_registered = 1;
            Focal_work(wake, FM_FOCAL_CHANGE_STOCK, xpp_focal_wake);
        }
#ifdef FM_FOCAL_LOOK
        const struct Focal_Theme *theme = FM_Look_theme(FOCAL_LOOK_MENU);
        static const struct Focal_Theme *arranged;
        if (theme != arranged) {
            unsigned int width = XPP_GL_LCD_WIDTH, height = XPP_GL_LCD_HEIGHT;
            (void)FM_FocalHost_outputSize(&width, &height);
            FM_XppFocal_menuPitch(theme, height);
            arranged = theme;
        }
#else
        const struct Focal_Theme *theme = &xpp_focal_theme;
        if (Focalized_themeAdjust) {
            xpp_focal_adjusted_theme = xpp_focal_theme;
            Focalized_themeAdjust(&xpp_focal_adjusted_theme, &xpp_focal_theme);
            theme = &xpp_focal_adjusted_theme;
        }
#endif
        FOCAL_THEME(theme) {
            if (xpp_focal_confirm && !xpp_focal_confirm_accepted()) xpp_focal_confirm_window();
            (void)xpp_focal_body_notice_screen();
            const enum xpp_focal_view view = xpp_focal_view();
            const int aspect_picker = xpp_focal_menu_aspect_picker(view);
            const int live = xpp_focal_live_translucent() || aspect_picker ||
                             xpp_focal_menu_effect_picker(view);
            FOCAL_LAYER(FOCAL_ID("focalized-xt20-page"),
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM},
                .backgroundColor = live ? (Clay_Color){0} : theme->background,
            ) {
                if (live && !aspect_picker) FM_XppFocal_liveSurround(~0u);
                FOCAL_LAYER(FOCAL_ID("focalized-xt20-list"),
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                               .layoutDirection = CLAY_TOP_TO_BOTTOM},
                ) {
                    xpp_focal_menu_tree_screen(view);
                    switch (view) {
                    case XPP_FOCAL_VIEW_RECIPE_QR: FM_RecipeQr_screen(); break;
                    case XPP_FOCAL_VIEW_REPORT: xpp_focal_report_screen(); break;
                    case XPP_FOCAL_VIEW_Q: FM_XppFocal_qScreen(); break;
                    case XPP_FOCAL_VIEW_Q_EDIT: FM_XppFocal_qEditScreen(); break;
                    case XPP_FOCAL_VIEW_FILM_EDITOR:
                        if (Focalized_xt20FilmEditorScreen) Focalized_xt20FilmEditorScreen();
                        break;
                    case XPP_FOCAL_VIEW_RECIPE_EDITOR:
                        FM_FocalEditorLive_root(FM_xpp_window_panel() == FM_XPP_PANEL_EVF ? 540 : 480);
                        break;
                    case XPP_FOCAL_VIEW_TONE_CURVE: Focalized_xt20ToneCurveScreen(); break;
                    case XPP_FOCAL_VIEW_RECEIVE: Focalized_xt20ReceiveBySoundScreen(); break;
                    case XPP_FOCAL_VIEW_LIVE_PICKER: (void)xpp_focal_live_picker(); break;
                    case XPP_FOCAL_VIEW_MIRROR: xpp_focal_menu_mirror_screen(); break;
                    default: break;
                    }
                    xpp_focal_menu_options_screen(view);
                }
#if XPP_FOCAL_HAS_TEXT_FIELDS
                /* The recipe editor draws the keyboard of its own names. */
                if (view != XPP_FOCAL_VIEW_RECIPE_EDITOR)
                    Focal_TextEntryScreen(&text_entry_overlay, FOCAL_ACCENT_BLUE,
                                          FOCALIZED_KEY_QUICK_MENU, 0);
#endif
            }
            FM_XppFocal_bannerScreen();
        }
    }
}
static void xpp_focal_screen(const void *opaque)
{
    xt20_crumb(2u, 0u); xpp_focal_screen__crumbed(opaque); xt20_crumb(2u, 1u);
}

int FM_XppFocal_hidden(void) { return xpp_focal_open && xpp_focal_hidden; }

/* Development-card flight recorder (xt20_flight.c). */
extern void Focalized_xt20FlightRecord(unsigned int event, unsigned int page)
    __attribute__((weak));
enum { XPP_FOCAL_FLIGHT_OPEN = 1, XPP_FOCAL_FLIGHT_CLOSE, XPP_FOCAL_FLIGHT_HIDE, XPP_FOCAL_FLIGHT_SHOW,
       XPP_FOCAL_FLIGHT_FAIL = 6 };
unsigned int FM_XppFocal_flightPage(void)
{
    return (xpp_focal_open ? 1u : 0u) | (xpp_focal_hidden ? 2u : 0u) | (xpp_focal_closing ? 4u : 0u) |
        (xpp_focal_q_mode ? 8u : 0u) | (xpp_focal_qedit_mode ? 16u : 0u);
}

static void xpp_focal_record_flight(unsigned int event, unsigned int page)
{
    if (Focalized_xt20FlightRecord) Focalized_xt20FlightRecord(event, page);
}

static void xpp_focal_component(Focal_LayerComponent *component, const void **props,
                           unsigned int *opening)
{
    *component = xpp_focal_open ? xpp_focal_screen : 0;
    if (props) *props = 0;
    if (opening) *opening = xpp_focal_open_serial;
}

#ifdef XPP_FOCAL_Q_SESSION
static void xpp_focal_q_closed(void);
static int xpp_focal_q_owns(void);
#endif

static void xpp_focal_close(void)
{
    xpp_focal_repeat_stop();
    xpp_focal_step_pending = 0;
    xpp_focal_close_queued = 0;
    xpp_focal_tap_ok_ms = 0;
#ifdef XPP_FOCAL_Q_SESSION
    xpp_focal_q_closed();
#endif
    if (!xpp_focal_open) return;
    xpp_focal_menu_closing();
    if (FM_RecipeQr_close) FM_RecipeQr_close();
#if XPP_FOCAL_HAS_TEXT_FIELDS
    xpp_focal_close_text_entry();
#endif
    xpp_focal_entry_end();
    (void)Focalized_xt20ImageQualityBack();
    xpp_focal_tap_reset();
    xpp_focal_fn_closing = 0;
    xpp_focal_own_ready = 0;
    xpp_focal_q_mode = 0;
    xpp_focal_qedit_mode = 0;
    clear_confirmation();
    xpp_focal_route_options = 0;
    xpp_focal_route_options_key = 0;
    xpp_focal_route_closing = 0;
    FM_XppFocal_menuPickedOptionClosed();
    FM_XppFocal_qReset();
    FM_XppFocal_qEditReset();
    /* A half-press keeps the curve, as the mod's own screen does. */
    if (xpp_focal_tone_curve_active()) Focalized_xt20ToneCurveApply();
    /* One that is closing may be about to open the film editor, or wait for it. */
    if (FM_FocalEditorLive_closed && !FM_FocalEditorLive_closed()) FM_FocalEditorLive_close(1);
    editor_play = EDITOR_PLAY_NONE;
    if (Focalized_xt20ToneCurveReset) Focalized_xt20ToneCurveReset();
    if (Focalized_xt20ReceiveBySoundReset) Focalized_xt20ReceiveBySoundReset();
    if (Focalized_xt20FilmEditorClose) Focalized_xt20FilmEditorClose();
    xpp_focal_open = 0;
    FM_XppFocal_menuReleaseGrouping();
    ++FM_XppFocal_probe.closes;
    xpp_focal_record_flight(XPP_FOCAL_FLIGHT_CLOSE, FM_XppFocal_flightPage());
    FM_FocalHost_touchClose();
    FM_FocalHost_redraw();
    FM_XppFocal_probe.active = 0;
}

static unsigned int xpp_focal_left_for_playback;
/* A row opened a stock screen that temporarily cleared menu_open (e.g. FOCUS
 * AREA): if stock returns to its menu screen without a MENU key and after GL
 * has fully retired, reopen Focal cleanly without skipping stock submits. */
static unsigned int xpp_focal_return_to_menu;
static unsigned int xpp_focal_menu_osd_screen, xpp_focal_return_menu_osd;

static void xpp_focal_playback_entered(void)
{
    xpp_focal_return_to_menu = 0;
    if (!xpp_focal_open || FM_CameraState_mode() != FM_CAMERA_STATE_PLAYBACK) return;
    xpp_focal_left_for_playback = 1;
    xpp_focal_native_handoff_begin();
    xpp_focal_close();
    FM_FocalHost_close();
}
FM_ON(FM_CameraStateChanged, xpp_focal_playback_entered);

static void xpp_focal_open_page(void)
{
    xpp_focal_return_to_menu = 0;
    xpp_focal_pending_key = 0;
    xpp_focal_tap_reset();
    Focalized_xt20ImageQualityReset();
    unsigned int width = XPP_GL_LCD_WIDTH, height = XPP_GL_LCD_HEIGHT;
    (void)FM_FocalHost_outputSize(&width, &height);
#ifdef FM_FOCAL_LOOK
    FM_XppFocal_menuReset(FM_Look_theme(FOCAL_LOOK_MENU), height);
#else
    FM_XppFocal_menuReset(&xpp_focal_theme, height);
#endif
    FM_XppFocal_qReset();
    FM_XppFocal_qEditReset();
    if (Focalized_xt20ToneCurveReset) Focalized_xt20ToneCurveReset();
    if (Focalized_xt20ReceiveBySoundReset) Focalized_xt20ReceiveBySoundReset();
    if (Focalized_xt20FilmEditorClose) Focalized_xt20FilmEditorClose();
    xpp_focal_q_mode = 0;
    xpp_focal_own_ready = 0;
    xpp_focal_qedit_mode = 0;
    clear_confirmation();
    xpp_focal_route_options = 0;
    xpp_focal_route_options_key = 0;
    xpp_focal_open = 1;
    FM_XppFocal_probe.failure = 0;
    xpp_focal_close_queued = 0;
    xpp_focal_tap_ok_ms = 0;
    xpp_focal_menu_opening();
    xpp_focal_stock_seen = 0;
    xpp_focal_fn_closing = 0;
    xpp_focal_wake_registered = 0;
    xpp_focal_hidden = 0;
    xpp_focal_panel = FM_xpp_window_panel();
    if (xpp_focal_left_for_playback) {
        xpp_focal_left_for_playback = 0;
        FM_XppGL_stockHandoffReturned();
    }
    FM_XppFocal_probe.panel = xpp_focal_panel;
    FM_XppFocal_bannerPrepare();
    FM_XppFocal_probe.hidden = 0;
    FM_XppFocal_probe.focused = 0;
    ++xpp_focal_open_serial;
    ++FM_XppFocal_probe.opens;
    FM_XppFocal_probe.active = 1;
    FM_FocalHost_touchOpen();
    FM_FocalHost_redraw();
    xpp_focal_record_flight(XPP_FOCAL_FLIGHT_OPEN, FM_XppFocal_flightPage());
    /* Stock may still be settling its menu position: follow it. */
    xpp_focal_follow();
}

void xpp_focal_input_sound(void)
{
    xpp_focal_publish_focus();
    FM_FocalHost_redraw();
    FM_FocalHost_inputSound();
    ++FM_XppFocal_probe.sound_returns;
}

/* Feedback after FM_FocalHost_dispatch: dispatch already scheduled the frame
 * and kept Focal_eventPlaced's placement-only fast path intact. */
void xpp_focal_dispatch_sound(void)
{
    xpp_focal_publish_focus();
    FM_FocalHost_inputSound();
    ++FM_XppFocal_probe.sound_returns;
}

/* Stock's tab follows Focal's (its UI mode changes with SET-UP): after the rail
 * rests, or at once when focus leaves the rail for the rows. */
/* Stock's tab follows Focal's rail only once the rail rests (camera, cap11fy:
 * the camera froze about 0.1 s after a rail move, with no Focal code running,
 * while stock handled the steering key). Moving along the rail sends stock no
 * keys and no longer switches it into SET-UP's mode and back on the way past. */
enum { XPP_FOCAL_STEER_SETTLE_MS = 700 };
unsigned int xpp_focal_steer_pending;
static unsigned int xpp_focal_steer_due_ms;

void xpp_focal_steer_now(void)
{
    if (!xpp_focal_steer_pending) return;
    xpp_focal_steer_pending = 0;
    unsigned int tab = FM_XppFocal_menuTab();
#ifdef FM_MENU_my_menu
    /* MY can remain on screen while the stock cursor stays in REC, on any
     * tab. Live pickers opened from MY need that mode. Stock's own MY MENU
     * can be empty: its tab then takes no cursor, and the walk there went
     * past it into SET-UP and back until it timed out. */
    if (tab == XPP_FOCAL_MENU_MY_TAB) {
        if (ui_mode != XPP_UI_MODE_SETUP_REC) return;
        tab = XPP_FOCAL_MENU_IQ_TAB;
    }
#endif
    /* A walk that would be refused is not started: OK would wait for it and be lost. */
    if (!FM_XppMenu_myEmpty(tab) && !xpp_focal_walk_refused(XPP_FOCAL_TAP_PARK, tab))
        xpp_focal_tap_start(XPP_FOCAL_TAP_PARK, tab);
}

void xpp_focal_steer_tab(void)
{
    xpp_focal_steer_pending = 1;
    xpp_focal_steer_due_ms = FM_FocalHost_timestampMs() + XPP_FOCAL_STEER_SETTLE_MS;
    xpp_focal_tap_arm(XPP_FOCAL_STEER_SETTLE_MS);
}

static void xpp_focal_steer_step(void)
{
    int wait;
    if (!xpp_focal_steer_pending) return;
    if (!xpp_focal_open || !xpp_focal_own_ready || xpp_focal_hidden) {
        xpp_focal_steer_pending = 0;
        return;
    }
    wait = (int)(xpp_focal_steer_due_ms - FM_FocalHost_timestampMs());
    if (wait > 0 || (xpp_focal_tap.kind != XPP_FOCAL_TAP_NONE && xpp_focal_tap.kind != XPP_FOCAL_TAP_REFUSED)) {
        xpp_focal_tap_arm(wait > 0 ? (unsigned int)wait : 50u);
        return;
    }
    xpp_focal_steer_now();
}

static int xpp_focal_repeat_eligible(void)
{
    return xpp_focal_open && !xpp_focal_hidden && xpp_focal_own_ready &&
        !xpp_focal_close_queued && !xpp_focal_confirm &&
        !xpp_focal_q_mode && !xpp_focal_qedit_mode &&
        !xpp_focal_film_editor_active() && !xpp_focal_tone_curve_active() &&
        !Focalized_xt20NativeFn() && Focalized_xt20ImageQualityPageIndex() == 0 &&
        !FM_XppFocal_myMenuList(menu_node.table) &&
        (xpp_focal_menu_can_repeat() || FM_XppFocal_menuOwnOption());
}

static void xpp_focal_repeat_step(void)
{
    const unsigned int key = __atomic_load_n(&xpp_focal_repeat_key, __ATOMIC_ACQUIRE);
    if (!key) return;
    if (!xpp_focal_repeat_eligible() || xpp_focal_held_key != key) {
        xpp_focal_repeat_stop();
        return;
    }
    const unsigned int alive = __atomic_load_n(&xpp_focal_repeat_alive_ms, __ATOMIC_ACQUIRE);
    const unsigned int now = FM_FocalHost_timestampMs();
    if ((int)(now - alive) > XPP_FOCAL_REPEAT_ALIVE_MS) {
        xpp_focal_repeat_stop();
        return;
    }
    const int wait = (int)(xpp_focal_repeat_due_ms - now);
    if (wait > 0) {
        if (!__atomic_load_n(&xpp_focal_repeat_timer_armed, __ATOMIC_ACQUIRE))
            xpp_focal_repeat_arm((unsigned int)wait);
        return;
    }
    if (!xpp_focal_step_ready(now)) {
        xpp_focal_repeat_arm(XPP_FOCAL_REPEAT_POLL_MS);
        return;
    }
    const FM_FocalMark before = FM_FocalHost_requestedMark();
    int taken = 0;
    if (FM_XppFocal_menuOwnOption()) {
        const unsigned int focus = FM_XppFocal_menuOwnOptionRow();
        FM_XppFocal_menuOwnOptionFocus(FM_XppFocal_ownListStep(
            focus, xpp_focal_repeat_dir == FOCAL_UP ? -1 : 1));
        xpp_focal_input_sound();
        taken = 1;
    } else {
        struct Focal_Event event = {
            .kind = FOCAL_MOVE,
            .direction = xpp_focal_repeat_dir,
            .time_ms = now,
            .held = 1,
        };
        taken = xpp_focal_menu_repeat_step(&event);
        if (taken < 0) {
            xpp_focal_repeat_arm(XPP_FOCAL_REPEAT_POLL_MS);
            return;
        }
        if (taken > 0) xpp_focal_dispatch_sound();
    }
    if (taken > 0) xpp_focal_step_record(before, now);
    xpp_focal_repeat_due_ms = now + XPP_FOCAL_REPEAT_PERIOD_MS;
    xpp_focal_repeat_arm(XPP_FOCAL_REPEAT_PERIOD_MS);
}

/* OK (or a tap) on row `row` of `tab`: White Balance and Film Simulation open
 * Focal's own choices, a section page or value list opens at once, and stock's
 * own screens are handed to stock, whose cursor is walked to the row beneath
 * the page before its OK. */
static void xpp_focal_own_action(unsigned int tab, unsigned int row)
{
    unsigned int current;
    if (!FM_XppFocal_menuOwnMode()) return;
    FM_XppFocal_menuFinishOptionExit();
    if (tab == XPP_FOCAL_MENU_IQ_TAB && !FM_XppFocal_menuSectionActive()) {
        int setting = xpp_focal_edited_setting(FM_XppFocal_menuVisibleRowProperty(0, row));
        if (setting >= 0 && Focalized_xt20ImageQualityActivate((unsigned int)setting) > 0) {
            ++xpp_focal_live_serial;
            FM_FocalHost_redraw();
            return;
        }
    }
    const int opening_grouped_section =
        FM_XppFocal_menuGrouped() && !FM_XppFocal_menuSectionActive();
    switch (FM_XppFocal_menuSectionOpen(tab, row, FM_XppFocal_menuTop(), &current)) {
    case 1:
        FM_XppFocal_menuOwnOptionOpen(FM_XppFocal_ownListId(),
                                        FM_XppFocal_ownListCount(), current);
        FM_FocalHost_redraw();
        return;
    case 2:
        if (opening_grouped_section)
            xpp_focal_menu_section_park(menu_node.table);
        (void)FM_XppFocal_menuSectionSync();
        xpp_focal_input_sound();
        FM_FocalHost_redraw();
        return;
    case 4:
        /* A value or a stock text field set in place: the row stays on
         * Focal's page and never hands off to stock. */
        xpp_focal_menu_row_done();
        xpp_focal_input_sound();
        FM_FocalHost_redraw();
        return;
    case 5:
        /* OK kept a value of a list stock closes with it, as ISO's. */
        xpp_focal_menu_section_done();
        FM_FocalHost_redraw();
        return;
    default:
        break;
    }
    xpp_focal_tap_start_open(tab, row);
}

static unsigned int xpp_focal_focused_image_property(void)
{
    unsigned int tab = FM_XppFocal_menuTab(), row = FM_XppFocal_menuFocus();
    FM_XppFocal_menuResolveNative(&tab, &row);
    return tab == XPP_FOCAL_MENU_IQ_TAB ? FM_XppFocal_menuVisibleRowProperty(tab, row) : 0;
}

void xpp_focal_own_activate(void)
{
    unsigned int tab = FM_XppFocal_menuTab(), row = FM_XppFocal_menuFocus();
    FM_XppFocal_menuResolveNative(&tab, &row);
    if (!FM_XppFocal_menuOwnSelectable(tab, row)) return;
    if (FM_XppMenu_myEmpty(tab)) {
        xpp_focal_menu_open_my_setting();
        return;
    }
    /* Hold activation until stock reaches the tab and its recording mode. */
    xpp_focal_steer_now();
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_PARK && xpp_focal_tap.target == FM_XppFocal_menuTab()) {
        xpp_focal_tap.open_on_focus = FM_XppFocal_menuFocus() + 1u;
        return;
    }
    xpp_focal_own_action(tab, row);
}

/* OK (or a tap) on a section row: the same, one level down. */
void xpp_focal_own_section_activate(void)
{
    struct FM_XppFocalSectionLevel level;
    if (!FM_XppFocal_menuSectionLevel(&level)) return;
    xpp_focal_own_action(level.tab, level.row);
}

/* BACK inside a section: close one level. Stock follows up one level when it
 * entered a section (a handoff left it there). */
void xpp_focal_own_section_back(void)
{
    FM_XppFocal_menuFinishOptionExit();
    struct FM_XppFocalSectionLevel level, closed;
    if (!FM_XppFocal_menuSectionLevel(&closed) || !FM_XppFocal_menuSectionClose()) return;
    if (FM_XppFocal_menuSectionLevel(&level)) {
        (void)FM_XppFocal_menuSectionSync();
    } else {
        /* Back on the tab's rows, at the row the section was opened from. */
        FM_XppFocal_menuPlaceNative(closed.tab, closed.tab_row);
        FM_XppFocal_menuTopSet(closed.tab_top);
    }
    if ((xpp_focal_tap.kind == XPP_FOCAL_TAP_NONE || xpp_focal_tap.kind == XPP_FOCAL_TAP_REFUSED) &&
        menu_node.key == closed.key) {
        /* LEFT goes to the native parent without closing SET UP after a
         * display adjustment has left stock inside SCREEN SET-UP. */
        xpp_focal_tap_start(XPP_FOCAL_TAP_BACK, XPP_KEY_LEFT);
    }
    xpp_focal_input_sound();
}

/* Focal's own value list (X70 model): stock stays parked on its tab. */
void xpp_focal_own_option_close(void)
{
    FM_XppFocal_menuOwnOptionClose();
    FM_FocalHost_redraw();
}

void xpp_focal_own_option_choose(unsigned int row)
{
    if (!FM_XppFocal_ownListApply(row)) return;
    FM_XppFocal_menuOwnOptionClose();
    FM_XppFocal_menuInvalidate();
    xpp_focal_input_sound();
    FM_FocalHost_redraw();
}

int xpp_focal_page_choice(unsigned int row)
{
    unsigned int current;
    if (!FM_XppFocal_menuEngineChild(menu_node.table)) return 0;
    FM_XppFocal_menuFinishOptionExit();
    if (!FM_XppFocal_menuPageChoice(row, &current)) {
        /* An action may change a row's caption while keeping the same table. */
        FM_XppFocal_menuInvalidate();
        return 0;
    }
    FM_XppFocal_menuOwnOptionOpen(FM_XppFocal_ownListId(),
                                    FM_XppFocal_ownListCount(), current);
    FM_FocalHost_redraw();
    return 1;
}

/* Stock's position when a key went to it: following stops once it changes. */
static unsigned int xpp_focal_watch_key, xpp_focal_watch_row;
static const void *xpp_focal_watch_table;

/* A key went to stock's menu: follow its menu position until it changes (or
 * stock leaves its menu), for at most XPP_FOCAL_WATCH_MS. */
void xpp_focal_follow(void)
{
    xpp_focal_watch_table = menu_node.table;
    xpp_focal_watch_key = menu_node.key;
    xpp_focal_watch_row = menu_node.row;
    xpp_focal_watch = 1;
    xpp_focal_watch_since = FM_FocalHost_timestampMs();
    FM_FocalHost_schedule();
}

/* Follow stock's table and visible row map. Only reviewed list tables use the
 * child page; special and unclassified screens keep stock's renderer. */

extern int FM_XppFocal_menuStockValues(const void *table, unsigned int key);

static int xpp_focal_sync_child(const void *table, unsigned int key, unsigned int raw_row,
                           int *changed)
{
    unsigned int kind = FM_XppFocal_menuChildPrepare(table, key);
    unsigned int rows = FM_XppFocal_menuChildVisibleRows();
    unsigned int row = FM_XppFocal_menuChildVisibleCursor();
    unsigned int raw_rows = FM_XppFocal_menuChildRawRows();
    if (key == XPP_FOCAL_MY_MENU_ADD_TABLE) raw_row = 0;
    if (!kind || !rows || row >= rows || raw_row >= raw_rows) return 0;
    *changed |= FM_XppFocal_menuChildSync(key, kind, FM_XppFocal_tapOptionRow(row), rows, raw_row, raw_rows);
    return 1;
}

/* Place the page's own focus and rail from stock's top-level position: the tab
 * list row (`listed`) or a tab's row. */
static void xpp_focal_place_own(unsigned int key, unsigned int raw_row, int listed)
{
    xpp_focal_route_key = key;
    xpp_focal_route_row = raw_row;
    xpp_focal_route_listed = (unsigned int)listed;
    if (listed >= 0) {
        FM_XppFocal_menuSelectTab((unsigned int)listed);
    } else {
        unsigned int tab = (unsigned int)FM_XppMenu_tabOfKey(key);
        unsigned int row = FM_XppFocal_menuOwnRowOfRaw(tab, raw_row);
        FM_XppFocal_menuPlaceNative(tab, row == ~0u ? 0u : row);
        (void)FM_XppFocal_menuFocusRail(0);
    }
}

static void xpp_focal_sync(void)
{
    unsigned int key = menu_node.key, raw_row = menu_node.row;
    unsigned int tabs = FM_XppFocal_menuTabCount();
    const void *table = menu_node.table;
    int visible = 1, changed = 0;
    /* Stock's dialog belongs to the screen it was opened from: the page stays
     * hidden while stock's node stays there, and gives the dialog up when the
     * node moves or the menu closes. */
    if (xpp_focal_confirm && (!menu_open || menu_node.table != xpp_focal_confirm_table ||
                         menu_node.key != xpp_focal_confirm_key)) {
        clear_confirmation();
        changed = 1;
    }
    if (!xpp_focal_last_sync_seen || table != xpp_focal_last_sync_table || key != xpp_focal_last_sync_key) {
        if (xpp_focal_last_sync_seen) FM_XppFocal_menuInvalidate();
        xpp_focal_last_sync_table = table;
        xpp_focal_last_sync_key = key;
        xpp_focal_last_sync_seen = 1;
    }
    /* BACK from a row's own stock screen (AF-C CUSTOM SETTINGS) moves the node
     * to the tab about half a second before stock leaves that screen, and until
     * it has, stock answers "disabled" for rows such as FOCUS AREA. Read the
     * states again under the screen stock settles on. */
    if (osd_current_screen != xpp_focal_states_screen) {
        xpp_focal_states_screen = osd_current_screen;
        if (!xpp_focal_hidden) {
            FM_XppFocal_menuInvalidate();
            changed = 1;
        }
    }
    if (xpp_focal_menu_rows_loaded()) {
        FM_XppFocal_menuInvalidate();
        changed = 1;
    }
    if (xpp_focal_qedit_mode && !FM_XppFocal_qEditGridTable(table, key) &&
        !FM_XppFocal_qEditListTable(table, key) && !FM_XppFocal_fnListTable(table, key)) {
        xpp_focal_qedit_mode = 0;
        FM_XppFocal_qEditReset();
        changed = 1;
    }
    if (FM_XppFocal_qTable(table, key)) {
        xpp_focal_own_ready = 0;
        if (xpp_focal_qedit_mode) {
            xpp_focal_qedit_mode = 0;
            FM_XppFocal_qEditReset();
            changed = 1;
        }
        if (!xpp_focal_q_mode) {
            xpp_focal_q_mode = 1;
            changed = 1;
        }
        if (FM_XppFocal_qSync(table, raw_row)) changed = 1;
    } else if (FM_XppFocal_qEditGridTable(table, key)) {
        xpp_focal_own_ready = 0;
        if (xpp_focal_q_mode) {
            xpp_focal_q_mode = 0;
            FM_XppFocal_qReset();
            changed = 1;
        }
        if (xpp_focal_qedit_mode != 1u) {
            xpp_focal_qedit_mode = 1u;
            FM_XppFocal_menuChildReset();
            FM_XppFocal_menuChildClear();
            changed = 1;
        }
        if (FM_XppFocal_qEditSyncGrid(table, raw_row)) changed = 1;
    } else if (FM_XppFocal_qEditListTable(table, key)) {
        xpp_focal_own_ready = 0;
        unsigned int visible_rows = xpp_menu_current_visible_row_count();
        unsigned int visible_row = xpp_menu_current_visible_cursor();
        if (xpp_focal_q_mode) {
            xpp_focal_q_mode = 0;
            FM_XppFocal_qReset();
            changed = 1;
        }
        if (visible_rows && visible_row < visible_rows) {
            if (xpp_focal_qedit_mode != 2u) {
                xpp_focal_qedit_mode = 2u;
                changed = 1;
            }
            if (FM_XppFocal_qEditSyncList(table, FM_XppFocal_tapOptionRow(visible_row), visible_rows)) changed = 1;
        } else {
            if (xpp_focal_qedit_mode) {
                xpp_focal_qedit_mode = 0;
                FM_XppFocal_qEditReset();
                changed = 1;
            }
            visible = 0;
        }
    } else if (FM_XppFocal_fnListTable(table, key)) {
        /* An Fn button held on the shooting screen: its functions. */
        xpp_focal_own_ready = 0;
        if (xpp_focal_q_mode) {
            xpp_focal_q_mode = 0;
            FM_XppFocal_qReset();
        }
        const int synced = FM_XppFocal_fnListSync(table, xpp_menu_current_visible_row_count());
        if (synced) changed = 1;
        xpp_focal_qedit_mode = synced < 0 ? 0u : 3u;
        visible = synced >= 0;
    } else if (xpp_focal_q_mode) {
        /* Stock left Q for a screen of its own: it draws that one. */
        xpp_focal_q_mode = 0;
        FM_XppFocal_qReset();
        visible = 0;
        changed = 1;
    } else if (Focalized_xt20MenuPickerOpen(table, key)) {
        ++xpp_focal_live_serial;
        changed = 1;
    } else if (xpp_focal_tap_holds_page() || FM_XppFocal_tapDismissing()) {
        /* Keep the Focal page while stock enters or leaves a covered node. */
        xpp_focal_own_ready = 1;
    } else if (Focalized_xt20ImageQualityPageIndex() == 0) {
        int listed = key == XPP_FOCAL_MENU_TAB_LIST_KEY ?
            FM_XppFocal_menuTabOfListRow(table, raw_row) : -1;
        int tab_of_key = FM_XppMenu_tabOfKey(key);
        int is_tab = tab_of_key >= 0 && (unsigned int)tab_of_key < tabs &&
            FM_XppFocal_menu_is_tab(table, (unsigned int)tab_of_key);
        struct FM_XppFocalSectionLevel level;
        int section = FM_XppFocal_menuSectionLevel(&level);
        if (section && !FM_XppFocal_menuOwnMode()) {
            FM_XppFocal_menuSectionReset();
            section = 0;
        }
        ++FM_XppFocal_probe.syncs;
        FM_XppFocal_probe.sync_key = key;
        FM_XppFocal_probe.sync_row = raw_row;
        FM_XppFocal_probe.sync_tab = (unsigned int)listed;
        if (section) {
            /* A section page Focal owns stays on screen while stock is parked
             * at the tab or on an ancestor after a native handoff. Another
             * tab drops it, and a native screen outside the path hides it. */
            int stock_tab = is_tab ? tab_of_key : listed;
            int local_group = FM_XppFocal_menuGrouped() && stock_tab >= 0 &&
                stock_tab < XPP_FOCAL_SHOOTING_TABS &&
                level.tab < XPP_FOCAL_SHOOTING_TABS &&
                !(xpp_menu_route_running && xpp_menu_route_running());
            const int parked = xpp_focal_menu_parked(table);
            if (stock_tab >= 0 && stock_tab != (int)level.tab && !local_group && !parked) {
                FM_XppFocal_menuSectionReset();
                section = 0;
            } else if (is_tab || listed >= 0 ||
                       FM_XppFocal_menuSectionNext(level.tab, level.row, table, key, 0) != ~0u) {
                if (!xpp_focal_own_ready) {
                    FM_XppFocal_menuChildReset();
                    FM_XppFocal_menuSectionRefresh();
                }
                xpp_focal_own_ready = 1;
                if (FM_XppFocal_menuSectionSync()) changed = 1;
                visible = 1;
            } else {
                xpp_focal_own_ready = 0;
                if ((FM_XppFocal_menuEngineChild(table) || FM_XppFocal_myMenuList(table) ||
                     FM_XppFocal_menuStockValues(table, key)) &&
                    xpp_focal_tap.kind != XPP_FOCAL_TAP_OPEN)
                    visible = xpp_focal_sync_child(table, key, raw_row, &changed);
                else if (xpp_focal_tap.kind != XPP_FOCAL_TAP_OPEN)
                    visible = 0;
            }
        } else if (listed >= 0 || is_tab) {
            /* X70 model: at stock's top level Focal owns the rail and rows.
             * Its focus is placed from stock once (the page opening, or stock
             * returning from a row's section, value list or screen); after
             * that stock's tab-list and tab cursors are steered beneath the
             * page and never move Focal's focus. A native menu route
             * (lib/menu/navigation) moves those cursors with stock commands
             * and no keys, so while it runs (and once after it ends) stock's
             * cursor is the truth here and a move is placed as it arrives. */
            int route_running = xpp_menu_route_running && xpp_menu_route_running();
            if (!xpp_focal_own_ready) {
                FM_XppFocal_menuChildReset();
                FM_XppFocal_menuChildClear();
                FM_XppFocal_menuInvalidate();
                /* A menu route places from stock; a MENU press as the user chose. */
                if (!xpp_focal_menu_place_opening(route_running))
                    xpp_focal_place_own(key, raw_row, listed);
                xpp_focal_own_ready = 1;
                changed = 1;
            } else if ((route_running || xpp_focal_route_was_running) &&
                       (key != xpp_focal_route_key || raw_row != xpp_focal_route_row ||
                        (unsigned int)listed != xpp_focal_route_listed)) {
                xpp_focal_place_own(key, raw_row, listed);
                xpp_focal_tree_reseed();
                changed = 1;
            }
            xpp_focal_route_was_running = (unsigned int)route_running;
        } else {
            xpp_focal_own_ready = 0;
            visible = xpp_focal_sync_child(table, key, raw_row, &changed);
            if (!visible)
                FM_XppFocal_menuChildClear();
        }
    }
    /* The shared question covers stock until it has canceled or needs to
     * show the progress of an accepted operation. */
    const unsigned int asking = xpp_focal_confirm && !xpp_focal_confirm_accepted();
    FM_XppFocal_probe.confirm_open = asking;
    if (asking != xpp_focal_confirm_asking) {
        xpp_focal_confirm_asking = asking;
        changed = 1;
    }
    if (xpp_focal_confirm && xpp_focal_confirm_accepted()) {
        xpp_focal_own_ready = 0;
        visible = 0;
    }
    if (xpp_focal_native_dialog()) visible = 0;
    /* A mounted runtime may keep following the stock node while stock draws
     * it. Only cover scanout when the tree or a specialized page can draw. */
    if (!asking && xpp_focal_view() == XPP_FOCAL_VIEW_STOCK) visible = 0;
    if (visible == (int)xpp_focal_hidden) {
        xpp_focal_hidden = !visible;
        FM_XppFocal_probe.hidden = xpp_focal_hidden;
        ++FM_XppFocal_probe.stock_screens;
        xpp_focal_record_flight(visible ? XPP_FOCAL_FLIGHT_SHOW : XPP_FOCAL_FLIGHT_HIDE,
                                   FM_XppFocal_flightPage());
        /* The page stays mounted while stock shows a screen of its own: only
         * the window hides (the host asks FM_XppFocal_hidden). Releasing
         * the toolkit and scanout lease here let stock's screen allocate into
         * the freed graphics memory, and the 3.75 MiB lease then no longer
         * fit when the page came back. */
        if (visible) {
            FM_XppGL_stockHandoffReturned();
            xpp_focal_wake_registered = 0;
            FM_XppFocal_menuInvalidate();
            FM_FocalHost_touchOpen();
        }
        else {
            xpp_focal_repeat_stop();
            xpp_focal_step_pending = 0;
            /* A row's final OK brought stock here, not a dialog. */
            if (xpp_focal_tap_ok_ms && menu_open && !xpp_focal_confirm && !xpp_focal_native_dialog() &&
                FM_FocalHost_timestampMs() - xpp_focal_tap_ok_ms < XPP_FOCAL_CLOSE_QUEUED_MS)
                xpp_focal_arrival_begin();
            xpp_focal_native_handoff_begin();
            FM_FocalHost_touchClose();
        }
        changed = 1;
    }
    if (changed) {
        xpp_focal_publish_focus();
        FM_FocalHost_redraw();
    }
}

/* Stock's Q editor (EDIT/SAVE QUICK MENU, tables 347 and 460) runs with
 * menu_open set in SETUP_REC (ui_mode 5, from SET-UP or held Q) or REC (3).
 * When it exits to REC, menu_open clears to 0 while menu_node.key can stay
 * 347 (stale), so menu_open must be set. Never PLAY, updater or JIG. */
int xpp_focal_qedit_at(const void *table, unsigned int key)
{
    return menu_open && (FM_XppFocal_qEditGridTable(table, key) ||
                         FM_XppFocal_qEditListTable(table, key) ||
                         FM_XppFocal_fnListTable(table, key));
}

static int xpp_focal_qedit_stock_mode(void)
{
    return ui_mode == XPP_UI_MODE_REC || ui_mode == XPP_UI_MODE_SETUP_REC;
}

int xpp_focal_qedit_can_enter(const void *table, unsigned int key)
{
#ifdef XPP_FOCAL_Q_SESSION
    /* The page's own editor, still closing: not stock's screen to open over. */
    if (xpp_focal_q_owns()) return 0;
#endif
    return !xpp_focal_open && xpp_focal_qedit_at(table, key) && xpp_focal_qedit_stock_mode() &&
        FM_XppFocal_probe.registered && !FM_XppFocal_probe.error &&
        !FM_FocalHost_failed() && !FM_FEATURE_HIDDEN();
}

/* Stock's Q screen is open but the page is not: the Q press reached the page
 * while it was still open from the Q editor, and the editor-exit close then
 * fired during stock's Q-open lag, before any pending open was queued. The
 * menu submit schedules this step (scene_cover.c); stock's own Q table is
 * the only screen taken over this way, exactly as the pending path takes it. */
int xpp_focal_q_reopen_due(void)
{
    if (xpp_focal_q_reopen_since &&
        FM_FocalHost_timestampMs() - xpp_focal_q_reopen_since >= XPP_FOCAL_SWITCHING_MS)
        xpp_focal_q_reopen_since = 0;
    return xpp_focal_q_reopen_since != 0;
}

/* Only after a close that stock started (its menu byte read 0): a page the
 * user closed leaves stock's Q closing, and that must not reopen it. */
static int xpp_focal_q_can_enter(const void *table, unsigned int key)
{
    return !xpp_focal_open && xpp_focal_q_reopen_due() && menu_open &&
        ui_mode == XPP_UI_MODE_REC && FM_XppFocal_qTable(table, key) &&
        FM_XppFocal_probe.registered && !FM_XppFocal_probe.error &&
        !FM_FocalHost_failed() && !FM_FEATURE_HIDDEN();
}

/* HIDE FEATURES > FOCALIZED UI. While hidden, MENU opens the stock menu. */
FM_FEATURE("FOCALIZED UI");

/* A hosted command must close the stock menu without sending BACK through
 * the declared SET-UP page, where it only pops that page. */
int FM_XppFocal_closeMenu(void)
{
    if (!xpp_focal_open || !menu_open) return 0;
    xpp_focal_steer_pending = 0;
    xpp_focal_tap_start(XPP_FOCAL_TAP_CLOSE, 0);
    return xpp_focal_tap.kind == XPP_FOCAL_TAP_CLOSE;
}

/* Stock's keys for a close are queued; physical presses wait for it. */

/* BACK closes the menu. In the shooting menus stock's own keys are queued at
 * once: BACK on its tab list, or LEFT to the tab list and BACK from a tab's
 * rows. The CLOSE walk, which waits for stock after each key, remains for a
 * menu opened from playback, another stock position, a running tap or a full
 * key queue. */
void xpp_focal_close_requested(void)
{
    xpp_focal_close_unsent = 0;
    xpp_focal_close_queued = 1;
    xpp_focal_close_queued_ms = FM_FocalHost_timestampMs();
}

void xpp_focal_close_stock(void)
{
    xpp_focal_steer_pending = 0;
    if ((xpp_focal_tap.kind == XPP_FOCAL_TAP_NONE || xpp_focal_tap.kind == XPP_FOCAL_TAP_REFUSED) &&
        menu_open && !ui_mode_pending &&
        (ui_mode == XPP_UI_MODE_REC || ui_mode == XPP_UI_MODE_SETUP_REC)) {
        const int stock_tab = FM_XppMenu_tabOfKey(menu_node.key);
        const int on_list = menu_node.key == XPP_FOCAL_MENU_TAB_LIST_KEY;
        const int in_tab = !on_list && stock_tab >= 0 &&
            (unsigned int)stock_tab < FM_XppFocal_menuTabCount() &&
            FM_XppFocal_menu_is_tab(menu_node.table, (unsigned int)stock_tab);
        if ((on_list || in_tab) && (on_list || xpp_menu_post_key(XPP_KEY_LEFT) == 0)) {
            /* With LEFT queued and no room for BACK, stock waits on its tab
             * list, where the next BACK passes straight through. */
            if (xpp_menu_post_key(XPP_KEY_DISP_B) == 0) xpp_focal_close_requested();
            xpp_focal_follow();
            return;
        }
    }
    xpp_focal_tap_start(XPP_FOCAL_TAP_CLOSE, 0);
    if (xpp_focal_tap.kind == XPP_FOCAL_TAP_CLOSE) {
        xpp_focal_close_requested();
        xpp_focal_close_unsent = 1;
    }
}

/* A held key repeats about every 60 ms, faster than a menu page is laid out and
 * drawn. Steps taken meanwhile kept the layout running and the draw waiting, so
 * the picture stood still until the key was released. A repeat now steps once
 * the frame of the step before it is on the screen. UP and DOWN in the menu's
 * rows have the page's own repeat (xpp_focal_repeat_step) instead. A step that asked for no
 * frame (the end of a list) lets the next one through after STOCK_REPEAT_WAIT_MS. */
#define XPP_FOCAL_STOCK_REPEAT_WAIT_MS 600u
static FM_FocalMark xpp_focal_key_mark;
static unsigned int xpp_focal_key_ms;
static int xpp_focal_repeat_waits(unsigned int phase)
{
    const unsigned int now = FM_FocalHost_timestampMs();
    if (phase == X70_MENU_KEY_REPEAT && xpp_focal_open &&
        !FM_FocalHost_presentedSince(xpp_focal_key_mark) &&
        now - xpp_focal_key_ms < XPP_FOCAL_STOCK_REPEAT_WAIT_MS) return 1;
    if (phase != X70_MENU_KEY_RELEASE) {
        xpp_focal_key_mark = FM_FocalHost_requestedMark() + 1u;
        xpp_focal_key_ms = now;
    }
    return 0;
}

extern int FM_XppFocal_qEditTabKey(int step, int turn, int choose);
extern void FM_XppFocal_qEditSwapOver(void);

/* The function list with tabs: UP, DOWN and the rear dial move the row, LEFT,
 * RIGHT and the front dial change the tab, OK or a dial's press takes the row.
 * BACK stays the list's own. 0 when the key is not the list's. */
static int xpp_focal_qedit_tab_key(unsigned int key, unsigned int phase)
{
    const int press = phase == X70_MENU_KEY_PRESS;
    const int held = press || phase == X70_MENU_KEY_REPEAT;
    int step = 0, turn = 0, choose = 0;
    if (key == XPP_KEY_UP || key == XPP_KEY_CMD_LEFT) step = -1;
    else if (key == XPP_KEY_DOWN || key == XPP_KEY_CMD_RIGHT) step = 1;
    else if (key == XPP_KEY_LEFT || key == XPP_KEY_CMD2_L) turn = -1;
    else if (key == XPP_KEY_RIGHT || key == XPP_KEY_CMD2_R) turn = 1;
    else if (key == XPP_KEY_EXE_M || key == XPP_KEY_CMD2_PUSH ||
             key == XPP_KEY_CMD_PUSH_REAR_DIAL) choose = 1;
    else return 0;
    if (!held || (choose && !press)) step = turn = choose = 0;
    if (!FM_XppFocal_qEditTabKey(step, turn, choose)) return 0;
    if (step || turn) FM_FocalHost_redraw();
    return 1;
}

#ifdef XPP_FOCAL_Q_SESSION
/* The Focal-owned Q session (q_session.h). Stock's Q press action keeps its
 * own guards and an assigned Q never reaches it; where it would open stock's Q
 * screen, the page opens the Q transaction of the menu controller alone. The
 * shooting screen stays stock's current screen for the whole session, so
 * stock's Q screen neither opens nor takes a key. */
extern __attribute__((long_call)) void fn_record_menu_open(unsigned int context);
extern __attribute__((long_call)) int ui_record_control_dispatch_candidate(void);
/* Stock's executor of a recorded menu command: the controller, then the
 * setting's apply and its follow-ups. */
extern __attribute__((long_call)) int menu_issue_setparam(void);
/* The controller alone, and the state copy the executor keeps around it. */
extern __attribute__((long_call)) int menu_operation_run(unsigned int command, unsigned int context,
                                                         unsigned int reason, unsigned int value);
extern __attribute__((long_call)) void menu_state_save(void);
extern __attribute__((long_call)) void menu_state_restore(void);
extern __attribute__((long_call)) void ui_screen_post(unsigned int screen);
/* Stock's shooting-screen action for its held-Q event, and the guard that makes
 * it put the event off (0x60: a setting's apply is still running). */
extern __attribute__((long_call)) int ui_rec_q_hold_action(void);
extern __attribute__((long_call)) int ui_rec_busy(unsigned int caller);
enum { XPP_Q_BUSY_CALLER = 0x60 };
/* The editor opened from Q: waiting for stock, on its way up, on screen. */
enum { XPP_Q_EDITOR_NONE, XPP_Q_EDITOR_DUE, XPP_Q_EDITOR_OPENING, XPP_Q_EDITOR_SHOWN };
enum { XPP_Q_EDITOR_POLL_MS = 100, XPP_Q_EDITOR_BUSY_POLL_MS = 20, XPP_Q_EDITOR_BUSY_MS = 1000 };
extern __attribute__((long_call)) void ui_exe_record(unsigned int command, unsigned int a,
                                                     unsigned int b, unsigned int c,
                                                     unsigned int d);
/* The exposure mode: a shutter dial or aperture ring to or from A changes it. */
extern volatile unsigned char input_record_mode;
static struct {
    /* The controller's Q transaction is open and is the page's, in this mode. */
    unsigned int open, mode;
    struct x70_timer timer;
    volatile unsigned int armed, expired;
    /* Q is down on the grid. */
    unsigned int q_down, q_pressed_ms;
    /* The editor opened from Q, and whether the last press in it ended it. */
    unsigned int editor, editor_ended, editor_ms;
    /* Commands stock's executor cannot take yet, oldest first, then the close
     * (its reason) that follows them. */
    unsigned int queue[8], queued, closing, waiting_ms;
    /* The close first puts back a function the list has not confirmed. */
    unsigned int discard;
    /* The transaction is the page's own EDIT/SAVE QUICK MENU, opened from Q
     * (END goes back there); a Q still down from the hold that opened it. */
    unsigned int editing, from_q, q_release;
    /* The transaction the page goes on to once the closing one is closed. */
    unsigned int next;
    /* Stock's INPUT says a menu is on the display (xpp_focal_q_on_display). */
    unsigned int on_display;
} xpp_focal_q_owned;
enum { XPP_Q_NEXT_NONE, XPP_Q_NEXT_Q, XPP_Q_NEXT_EDITOR };

static int xpp_focal_q_owns(void)
{
    return xpp_focal_q_owned.open != 0;
}

static int xpp_focal_q_transaction(void)
{
    if (!xpp_focal_q_owned.open || !menu_open) return 0;
    return xpp_focal_q_owned.editing ? xpp_focal_qedit_at(menu_node.table, menu_node.key) :
        FM_XppFocal_qTable(menu_node.table, menu_node.key);
}

static int xpp_focal_q_choices(void)
{
    return FM_XppFocal_qEditListTable(menu_node.table, menu_node.key);
}

static int xpp_focal_q_editor_session(void)
{
    return xpp_focal_q_owned.editing && !xpp_focal_q_owned.closing && xpp_focal_q_transaction() &&
        xpp_focal_open && ui_mode == XPP_UI_MODE_REC && !ui_mode_pending && !FM_FEATURE_HIDDEN();
}

static int xpp_focal_q_session(void)
{
    return !xpp_focal_q_owned.editing && !xpp_focal_q_owned.closing && xpp_focal_q_transaction() &&
        xpp_focal_open && xpp_focal_q_mode && ui_mode == XPP_UI_MODE_REC && !ui_mode_pending && !xpp_focal_confirm &&
        !FM_FEATURE_HIDDEN();
}

/* One command of the Q transaction. Moves, dial steps and the close in REC run
 * through stock's executor, as from its Q screen. Opening (and a close after
 * the mode left REC, or that waited too long) runs the controller alone: the executor's follow-up to an
 * open is the request to bring up stock's own screen. */
static int xpp_focal_q_command(unsigned int command, unsigned int reason)
{
    int done = 1;
    const unsigned int context = !xpp_focal_q_owned.editing ? XPP_Q_CONTEXT_Q :
        command != XPP_Q_COMMAND_OPEN && xpp_focal_q_choices() ? XPP_Q_CONTEXT_CHOICES :
        XPP_Q_CONTEXT_EDITOR;
    const int alone = command == XPP_Q_COMMAND_OPEN || ui_mode != XPP_UI_MODE_REC ||
        ((command == XPP_Q_COMMAND_CLOSE || xpp_focal_q_owned.discard) &&
         ui_rec_busy(XPP_Q_BUSY_CALLER));
    ui_exe_record(0x20u, command, context, reason, 0u);
    if (!alone) (void)menu_issue_setparam();
    /* The executor can still return before the controller ran, for a state
     * ui_rec_busy does not report. A lost move is a missed step; a lost close
     * left the transaction open without the page, and the next Q was stock's. */
    if (alone || (command == XPP_Q_COMMAND_CLOSE && xpp_focal_q_transaction())) {
        menu_state_save();
        done = menu_operation_run(command, context, reason, 0u);
        if (!done) menu_state_restore();
    }
    ui_exe_record(0u, 0u, 0u, 0u, 0u);
    return done;
}

/* While its own Q screen is up stock stops the continuous autofocus and marks
 * a menu on the display (INPUT's eCafCtrlFlag and eMenuDisplayMode), then
 * publishes INPUT; it takes both back when Q closes. The page does the same for
 * its transactions. Stock's follow-up to Q's own close already takes them back,
 * so only the other ways out do it here. Outside REC only the fields are set:
 * stock publishes INPUT itself when it enters a mode. */
extern __attribute__((long_call)) void ui_input_menu_display(unsigned int control);
extern __attribute__((long_call)) int rec_setparam_publish(void);
extern volatile unsigned char input_menu_display;
enum { XPP_Q_DISPLAY_OFF = 0xaa, XPP_Q_DISPLAY_ON = 0xab };

static void xpp_focal_q_on_display(unsigned int on)
{
    const unsigned int owned = xpp_focal_q_owned.on_display;
    xpp_focal_q_owned.on_display = on;
    if (input_menu_display == on || (!on && !owned)) return;
    ui_input_menu_display(on ? XPP_Q_DISPLAY_ON : XPP_Q_DISPLAY_OFF);
    if (ui_mode == XPP_UI_MODE_REC) (void)rec_setparam_publish();
}

/* Touches, queued like a command: the moves that reach a tile or slot, and the
 * list moves that reach a function, then its OK. */
enum { XPP_Q_FOCUS_TILE = 0x100, XPP_Q_CHOOSE_ROW = 0x200, XPP_Q_REASON_SHIFT = 16 };

/* One list move toward the touched function. Each applies the function it
 * passes, as stock's list does, so the next waits until stock took it. */
static int xpp_focal_q_choose(unsigned int row)
{
    if (!xpp_focal_q_choices() || row >= xpp_menu_current_visible_row_count()) return 1;
    const unsigned int from = xpp_menu_current_visible_cursor();
    if (from == row) {
        (void)xpp_focal_q_command(XPP_Q_COMMAND_LIST_LEAVE, XPP_Q_REASON_CLOSE);
        return 1;
    }
    /* Next to the row at once where stock's cursor can be put there: the one
     * move left applies it, and nothing it would have passed. */
    const unsigned int start = xpp_menu_focus_beside(row) ? xpp_menu_current_visible_cursor() : from;
    (void)xpp_focal_q_command(start < row ? XPP_Q_COMMAND_LIST_NEXT : XPP_Q_COMMAND_LIST_PREVIOUS,
                              XPP_Q_REASON_STEP);
    const unsigned int at = xpp_menu_current_visible_cursor();
    /* Give up on a move that did nothing or went past the row. */
    return at == from || (at != row && (at < row) != (from < row));
}

/* 0 when the command has more to do and stays first in the queue. */
static int xpp_focal_q_run(unsigned int command)
{
    unsigned int moves;
    if (command & XPP_Q_CHOOSE_ROW) return xpp_focal_q_choose(command & 0xffu);
    if (!(command & XPP_Q_FOCUS_TILE)) {
        const unsigned int reason = command >> XPP_Q_REASON_SHIFT;
        (void)xpp_focal_q_command(command & 0xffu, reason ? reason : XPP_Q_REASON_STEP);
        return 1;
    }
    command &= XPP_FOCAL_Q_TILES - 1u;
    for (moves = 0; moves < 6u && xpp_focal_q_transaction(); ++moves) {
        const unsigned int at = menu_node.row & (XPP_FOCAL_Q_TILES - 1u);
        if (at == command) break;
        (void)xpp_focal_q_command(
            at / XPP_FOCAL_Q_COLUMNS != command / XPP_FOCAL_Q_COLUMNS ?
                XPP_Q_COMMAND_DOWN : XPP_Q_COMMAND_RIGHT, XPP_Q_REASON_STEP);
    }
    return 1;
}

/* Runs the queued commands stock can take now. While a setting's apply is
 * still running its executor refuses the next command without a trace, which
 * is why stock's own Q asks ui_rec_busy first. 0: something still waits. */
static int xpp_focal_q_drain(void)
{
    unsigned int i;
    while (!ui_rec_busy(XPP_Q_BUSY_CALLER)) {
        if (!xpp_focal_q_owned.queued) {
            FM_XppFocal_qEditSwapOver();
            return 1;
        }
        if (xpp_focal_q_run(xpp_focal_q_owned.queue[0])) {
            --xpp_focal_q_owned.queued;
            for (i = 0; i < xpp_focal_q_owned.queued; ++i)
                xpp_focal_q_owned.queue[i] = xpp_focal_q_owned.queue[i + 1u];
        }
        xpp_focal_q_owned.waiting_ms = FM_FocalHost_timestampMs();
    }
    if (FM_FocalHost_timestampMs() - xpp_focal_q_owned.waiting_ms > XPP_Q_EDITOR_BUSY_MS) {
        xpp_focal_q_owned.queued = 0;
        FM_XppFocal_qEditSwapOver();
        return 1;
    }
    xpp_focal_tap_arm(XPP_Q_EDITOR_BUSY_POLL_MS);
    return 0;
}

static void xpp_focal_q_step(unsigned int command)
{
    const unsigned int limit = sizeof xpp_focal_q_owned.queue / sizeof *xpp_focal_q_owned.queue;
    if (!xpp_focal_q_owned.queued) xpp_focal_q_owned.waiting_ms = FM_FocalHost_timestampMs();
    if (xpp_focal_q_owned.queued < limit)
        xpp_focal_q_owned.queue[xpp_focal_q_owned.queued++] = command;
    (void)xpp_focal_q_drain();
    xpp_focal_follow();
    FM_FocalHost_redraw();
}

static void xpp_focal_q_released_to_stock(void)
{
    xpp_focal_q_owned.open = xpp_focal_q_owned.queued = xpp_focal_q_owned.closing = 0;
    xpp_focal_q_owned.discard = 0;
    xpp_focal_q_owned.next = XPP_Q_NEXT_NONE;
    xpp_focal_q_on_display(0);
}

/* Opens Q's transaction of the menu controller, or its editor's. */
static int xpp_focal_q_open_transaction(unsigned int editing)
{
    xpp_focal_q_owned.editing = editing;
    if (!xpp_focal_q_command(XPP_Q_COMMAND_OPEN, 0u)) {
        xpp_focal_q_owned.editing = 0;
        return 0;
    }
    xpp_focal_q_owned.open = 1;
    xpp_focal_q_owned.mode = input_record_mode;
    if (xpp_focal_q_transaction()) {
        xpp_focal_q_on_display(1);
        return 1;
    }
    if (menu_open) (void)xpp_focal_q_command(XPP_Q_COMMAND_CLOSE, XPP_Q_REASON_CLOSE);
    xpp_focal_q_released_to_stock();
    return 0;
}

static void xpp_focal_q_editor_step(void);

/* The open page goes on to its next transaction: held Q to the editor, END back
 * to Q. When the editor's does not open, stock's own hold action runs. */
static void xpp_focal_q_go_on(unsigned int next)
{
    if (xpp_focal_q_open_transaction(next == XPP_Q_NEXT_EDITOR)) {
        xpp_focal_follow();
        FM_FocalHost_redraw();
        return;
    }
    xpp_focal_close();
    if (next != XPP_Q_NEXT_EDITOR) return;
    xpp_focal_q_owned.q_release = 0;
    xpp_focal_q_owned.q_down = 1;
    xpp_focal_q_owned.editor = XPP_Q_EDITOR_DUE;
    xpp_focal_q_owned.editor_ms = FM_FocalHost_timestampMs();
    xpp_focal_q_editor_step();
}

/* The list's BACK, when the close asked for it and a function is still
 * unconfirmed. An OK that was waiting has run by now and left the list. 1: it
 * ran, so stock may be applying the old function. */
static int xpp_focal_q_discard(void)
{
    const int unconfirmed = xpp_focal_q_owned.discard && xpp_focal_q_owned.editing &&
        xpp_focal_q_choices();
    if (unconfirmed) (void)xpp_focal_q_command(XPP_Q_COMMAND_LIST_LEAVE, XPP_Q_REASON_REVERT);
    xpp_focal_q_owned.discard = 0;
    return unconfirmed;
}

/* Closes the transaction once the steps before it are done. The page is gone
 * by then, or waits for its next transaction; stock's Q screen request stays
 * answered here until it is closed. */
static void xpp_focal_q_finish(void)
{
    if (xpp_focal_q_transaction()) {
        if (ui_mode == XPP_UI_MODE_REC && !xpp_focal_q_drain()) return;
        if (xpp_focal_q_discard()) {
            xpp_focal_q_owned.waiting_ms = FM_FocalHost_timestampMs();
            if (ui_mode == XPP_UI_MODE_REC && !xpp_focal_q_drain()) return;
        }
        (void)xpp_focal_q_command(XPP_Q_COMMAND_CLOSE, xpp_focal_q_owned.closing);
    }
    const unsigned int next = xpp_focal_open && ui_mode == XPP_UI_MODE_REC && !ui_mode_pending &&
        !menu_open ? xpp_focal_q_owned.next : XPP_Q_NEXT_NONE;
    if (next == XPP_Q_NEXT_NONE) {
        const unsigned int waited = xpp_focal_q_owned.next;
        xpp_focal_q_released_to_stock();
        if (waited != XPP_Q_NEXT_NONE) xpp_focal_close();
        return;
    }
    xpp_focal_q_owned.open = xpp_focal_q_owned.queued = xpp_focal_q_owned.closing = 0;
    xpp_focal_q_owned.next = XPP_Q_NEXT_NONE;
    xpp_focal_q_go_on(next);
}

/* Closes the transaction and keeps the page for the next one. */
static void xpp_focal_q_switch(unsigned int next, unsigned int reason)
{
    xpp_focal_q_owned.next = next;
    xpp_focal_q_owned.closing = reason;
    xpp_focal_q_owned.waiting_ms = FM_FocalHost_timestampMs();
    xpp_focal_q_finish();
}

/* Ends the session, keeping the values as stock's Q does on every way out. */
static void xpp_focal_q_end(unsigned int reason)
{
    if (xpp_focal_q_owned.open && !xpp_focal_q_owned.closing) {
        xpp_focal_q_owned.closing = reason;
        xpp_focal_q_owned.waiting_ms = FM_FocalHost_timestampMs();
        xpp_focal_q_finish();
    }
    xpp_focal_close();
}

/* Opens the page on a transaction of its own: Q's, or its editor's. */
static int xpp_focal_q_begin_transaction(unsigned int editing)
{
    if (xpp_focal_q_owned.closing) {
        /* Q again before the last close ran: that close comes first. */
        xpp_focal_q_owned.queued = 0;
        if (xpp_focal_q_transaction()) {
            (void)xpp_focal_q_discard();
            (void)xpp_focal_q_command(XPP_Q_COMMAND_CLOSE, xpp_focal_q_owned.closing);
        }
        xpp_focal_q_released_to_stock();
    }
    if (ui_mode != XPP_UI_MODE_REC || ui_mode_pending || menu_open || xpp_focal_open ||
        !FM_XppFocal_probe.registered || FM_XppFocal_probe.error ||
        FM_FocalHost_failed() || FM_FEATURE_HIDDEN())
        return 0;
    if (!xpp_focal_q_open_transaction(editing)) return 0;
    xpp_focal_pending = 0;
    xpp_focal_q_reopen_since = 0;
    xpp_focal_open_page();
    return 1;
}

static int xpp_focal_q_begin(void)
{
    return xpp_focal_q_begin_transaction(0);
}

/* Stock's held-Q action asks this last quiet question before it leaves the
 * shooting screen for its editor's own ui mode; nonzero makes it do nothing.
 * The page opens the editor's transaction there and stays in REC. The function
 * check that follows (stock shows a warning) is asked first, so a refusal is
 * still stock's, as is the editor when the page cannot open. */
extern void ui_rec_q_hold_lock_call(void);
extern __attribute__((long_call)) int ui_setting_locked(unsigned int setting);
extern __attribute__((long_call)) int ui_rec_function_refused(unsigned int function);
enum { XPP_Q_HOLD_FUNCTION = 0x2a, XPP_Q_HOLD_SETTING = 0x158 };

static int xpp_focal_q_hold_locked(unsigned int setting)
{
    const int locked = ui_setting_locked(setting);
    const unsigned int from_q = xpp_focal_q_owned.editor == XPP_Q_EDITOR_DUE;
    if (locked || ui_rec_function_refused(XPP_Q_HOLD_FUNCTION)) return locked;
    if (!xpp_focal_q_begin_transaction(1)) return 0;
    xpp_focal_q_owned.from_q = from_q;
    xpp_focal_q_owned.q_release = 1;
    return 1;
}
FM_HOOK_BL_SITE(ui_rec_q_hold_lock_call, xpp_focal_q_hold_locked);

extern void ui_rec_q_open_dispatch_call(void);

/* Stock's dispatch of the Q it recorded: 0 is its "nothing more to do". */
static int xpp_focal_q_open_dispatch(void)
{
    if (xpp_focal_q_begin()) return 0;
    fn_record_menu_open(XPP_Q_CONTEXT_Q);
    return ui_record_control_dispatch_candidate();
}
FM_HOOK_BL_SITE(ui_rec_q_open_dispatch_call, xpp_focal_q_open_dispatch);

/* Stock's events after a step ask for its Q screen again, by the context alone.
 * While the page holds the transaction that screen is not open: the page
 * follows the step instead. */
extern void ui_q_screen_request_call(void);

static void xpp_focal_q_screen_request(unsigned int screen)
{
    if (!xpp_focal_q_owned.open) {
        ui_screen_post(screen);
        return;
    }
    xpp_focal_follow();
    FM_FocalHost_redraw();
}
FM_HOOK_BL_SITE(ui_q_screen_request_call, xpp_focal_q_screen_request);
extern void ui_q_editor_screen_request_call(void);
FM_HOOK_BL_SITE(ui_q_editor_screen_request_call, xpp_focal_q_screen_request);
extern void ui_q_choices_screen_request_call(void);
FM_HOOK_BL_SITE(ui_q_choices_screen_request_call, xpp_focal_q_screen_request);

/* The page failed under an open session: stock's Q takes over. */
static void xpp_focal_q_failed(void)
{
    const unsigned int editing = xpp_focal_q_owned.editing;
    if (!xpp_focal_q_owned.open) return;
    xpp_focal_q_end(XPP_Q_REASON_CLOSE);
    if (editing || ui_mode != XPP_UI_MODE_REC || ui_mode_pending || menu_open) return;
    fn_record_menu_open(XPP_Q_CONTEXT_Q);
    (void)ui_record_control_dispatch_candidate();
}

static int xpp_focal_q_tone_tile(void)
{
    return &FM_ToneCurve_quick && xpp_menu_quick_selected(&FM_ToneCurve_quick);
}

int FM_XppFocal_qSessionFocus(unsigned int tile)
{
    if (!xpp_focal_q_session() || tile >= XPP_FOCAL_Q_TILES) return 0;
    xpp_focal_q_step(XPP_Q_FOCUS_TILE | tile);
    return 1;
}

/* Touches in the page's own editor; 0 when the editor open is stock's. A tap
 * focuses a slot, and opens the list on the focused one. */
int FM_XppFocal_qSessionSlot(unsigned int slot)
{
    if (!xpp_focal_q_editor_session()) return 0;
    if (xpp_focal_q_choices() || slot >= XPP_FOCAL_Q_TILES || xpp_focal_q_owned.queued) return 1;
    xpp_focal_q_step((menu_node.row & (XPP_FOCAL_Q_TILES - 1u)) == slot ?
        XPP_Q_COMMAND_LIST_ENTER | XPP_Q_REASON_CLOSE << XPP_Q_REASON_SHIFT :
        XPP_Q_FOCUS_TILE | slot);
    return 1;
}

int FM_XppFocal_qSessionChoose(unsigned int row)
{
    if (!xpp_focal_q_editor_session()) return 0;
    if (xpp_focal_q_choices() && row <= 0xffu && !xpp_focal_q_owned.queued)
        xpp_focal_q_step(XPP_Q_CHOOSE_ROW | row);
    return 1;
}

int FM_XppFocal_qSessionDismiss(void)
{
    if (!xpp_focal_q_editor_session()) return 0;
    if (xpp_focal_q_choices() && !xpp_focal_q_owned.queued)
        xpp_focal_q_step(XPP_Q_COMMAND_LIST_LEAVE | XPP_Q_REASON_REVERT << XPP_Q_REASON_SHIFT);
    return 1;
}

int FM_XppFocal_qSessionEditing(void) { return xpp_focal_q_editor_session(); }

/* The open list's slot takes choice `theirs`, slot `slot` takes choice `ours`,
 * and the cursor comes back to slot `own`: stock's own assignment, twice. */
int FM_XppFocal_qSessionSwap(unsigned int theirs, unsigned int slot, unsigned int ours, unsigned int own)
{
    if (!xpp_focal_q_editor_session() || !xpp_focal_q_choices() || xpp_focal_q_owned.queued ||
        theirs > 0xffu || ours > 0xffu) return 0;
    const unsigned int steps[] = {
        XPP_Q_CHOOSE_ROW | theirs, XPP_Q_FOCUS_TILE | slot,
        XPP_Q_COMMAND_LIST_ENTER | XPP_Q_REASON_CLOSE << XPP_Q_REASON_SHIFT,
        XPP_Q_CHOOSE_ROW | ours, XPP_Q_FOCUS_TILE | own,
    };
    memcpy(xpp_focal_q_owned.queue, steps, sizeof steps);
    xpp_focal_q_owned.queued = sizeof steps / sizeof *steps;
    xpp_focal_q_owned.waiting_ms = FM_FocalHost_timestampMs();
    (void)xpp_focal_q_drain();
    xpp_focal_follow();
    FM_FocalHost_redraw();
    return 1;
}

/* 0 when the step is not the session's: the caller posts stock's dial key. */
int FM_XppFocal_qSessionDial(int direction)
{
    if (!direction || !xpp_focal_q_session() || xpp_focal_q_tone_tile()) return 0;
    xpp_focal_q_step(direction > 0 ? XPP_Q_COMMAND_DIAL_NEXT : XPP_Q_COMMAND_DIAL_PREVIOUS);
    return 1;
}

static void xpp_focal_q_hold_fire(void)
{
    __atomic_store_n(&xpp_focal_q_owned.armed, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&xpp_focal_q_owned.expired, 1u, __ATOMIC_RELEASE);
    FM_FocalHost_schedule();
}

static void xpp_focal_q_hold_stop(void)
{
    xpp_focal_q_owned.q_down = 0;
    if (__atomic_exchange_n(&xpp_focal_q_owned.armed, 0u, __ATOMIC_ACQ_REL))
        x70_timer_stop(&xpp_focal_q_owned.timer);
    __atomic_store_n(&xpp_focal_q_owned.expired, 0u, __ATOMIC_RELEASE);
}

/* The page closed (xpp_focal_close). A transaction it still holds closes too. */
static void xpp_focal_q_closed(void)
{
    xpp_focal_q_hold_stop();
    xpp_focal_q_owned.next = XPP_Q_NEXT_NONE;
    if (!xpp_focal_q_owned.open || xpp_focal_q_owned.closing) return;
    xpp_focal_q_owned.closing = XPP_Q_REASON_CLOSE;
    xpp_focal_q_owned.waiting_ms = FM_FocalHost_timestampMs();
    xpp_focal_q_finish();
}

/* Q again once END or Q left the editor that was opened from it. Any other way
 * out (half-press, PLAY, a mode control) stays out. */
static void xpp_focal_q_editor_step(void)
{
    if (xpp_focal_q_owned.editor == XPP_Q_EDITOR_DUE) {
        /* Released or timed out before stock could take the hold: no editor. */
        if (!xpp_focal_q_owned.q_down || menu_open || ui_mode != XPP_UI_MODE_REC || ui_mode_pending ||
            FM_FocalHost_timestampMs() - xpp_focal_q_owned.editor_ms > XPP_Q_EDITOR_BUSY_MS) {
            xpp_focal_q_owned.editor = XPP_Q_EDITOR_NONE;
            return;
        }
        if (ui_rec_busy(XPP_Q_BUSY_CALLER)) {
            xpp_focal_tap_arm(XPP_Q_EDITOR_BUSY_POLL_MS);
            return;
        }
        /* The release is stock's now, for its hold to see. */
        xpp_focal_q_owned.q_down = 0;
        xpp_focal_held_key = 0;
        (void)ui_rec_q_hold_action();
        if (xpp_focal_q_owned.open) {
            xpp_focal_q_owned.editor = XPP_Q_EDITOR_NONE;
            return;
        }
        xpp_focal_q_owned.editor = XPP_Q_EDITOR_OPENING;
        xpp_focal_q_owned.editor_ended = 0;
        xpp_focal_q_owned.editor_ms = FM_FocalHost_timestampMs();
        xpp_focal_tap_arm(XPP_Q_EDITOR_POLL_MS);
        return;
    }
    const int editor_table = menu_open && FM_XppFocal_qEditGridTable(menu_node.table, menu_node.key);
    if (xpp_focal_q_owned.editor == XPP_Q_EDITOR_OPENING) {
        if (editor_table)
            xpp_focal_q_owned.editor = XPP_Q_EDITOR_SHOWN;
        else if (FM_FocalHost_timestampMs() - xpp_focal_q_owned.editor_ms > XPP_FOCAL_PENDING_Q_MS)
            xpp_focal_q_owned.editor = XPP_Q_EDITOR_NONE;
        else
            xpp_focal_tap_arm(XPP_Q_EDITOR_POLL_MS);
        return;
    }
    if (menu_open) return;
    if (!xpp_focal_q_owned.editor_ended) {
        xpp_focal_q_owned.editor = XPP_Q_EDITOR_NONE;
        return;
    }
    /* The editor's own screen mode returns to REC first. */
    if (ui_mode != XPP_UI_MODE_REC || ui_mode_pending) {
        xpp_focal_tap_arm(XPP_Q_EDITOR_POLL_MS);
        return;
    }
    if (xpp_focal_open) xpp_focal_close();
    xpp_focal_q_owned.editor = XPP_Q_EDITOR_NONE;
    xpp_focal_closing = 0;
    (void)xpp_focal_q_begin();
}

static void xpp_focal_q_timer(unsigned int ms)
{
    if (!x70_timer_start(&xpp_focal_q_owned.timer, X70_TIMER_ONESHOT, ms, xpp_focal_q_hold_fire))
        __atomic_store_n(&xpp_focal_q_owned.armed, 1u, __ATOMIC_RELEASE);
}

/* The step (ui task): a Q held on the grid opens the page's EDIT/SAVE QUICK
 * MENU once Q's transaction is closed. */
static void xpp_focal_q_session_step(void)
{
    const int expired = __atomic_exchange_n(&xpp_focal_q_owned.expired, 0u, __ATOMIC_ACQ_REL);
    if (xpp_focal_q_owned.editor != XPP_Q_EDITOR_NONE) {
        xpp_focal_q_editor_step();
        return;
    }
    if (!xpp_focal_q_owned.open) return;
    if (!xpp_focal_q_transaction()) {
        /* Stock closed or moved the controller itself. */
        xpp_focal_q_released_to_stock();
        return;
    }
    if (xpp_focal_q_owned.closing) {
        xpp_focal_q_finish();
        return;
    }
    /* Stock's Q closes when the exposure mode changes. */
    if (ui_mode != XPP_UI_MODE_REC || ui_mode_pending || FM_FEATURE_HIDDEN() ||
        input_record_mode != xpp_focal_q_owned.mode) {
        xpp_focal_q_end(xpp_focal_q_owned.editing ? XPP_Q_REASON_CLOSE : XPP_Q_REASON_LEAVE);
        return;
    }
    if (xpp_focal_q_owned.queued) {
        (void)xpp_focal_q_drain();
        xpp_focal_follow();
        FM_FocalHost_redraw();
    }
    if (expired && xpp_focal_q_owned.q_down && xpp_focal_q_session()) {
        if (xpp_focal_q_owned.queued || ui_rec_busy(XPP_Q_BUSY_CALLER)) {
            __atomic_store_n(&xpp_focal_q_owned.expired, 1u, __ATOMIC_RELEASE);
            xpp_focal_tap_arm(XPP_Q_EDITOR_BUSY_POLL_MS);
            return;
        }
        if (!ui_setting_locked(XPP_Q_HOLD_SETTING) && !ui_rec_function_refused(XPP_Q_HOLD_FUNCTION)) {
            xpp_focal_q_hold_stop();
            xpp_focal_q_owned.from_q = 1;
            xpp_focal_q_owned.q_release = 1;
            xpp_focal_q_switch(XPP_Q_NEXT_EDITOR, XPP_Q_REASON_CLOSE);
            return;
        }
        /* Stock refuses the editor in its own words. */
        xpp_focal_q_end(XPP_Q_REASON_CLOSE);
        xpp_focal_q_owned.q_down = 1;
        xpp_focal_q_owned.editor = XPP_Q_EDITOR_DUE;
        xpp_focal_q_owned.editor_ms = FM_FocalHost_timestampMs();
        xpp_focal_q_editor_step();
    }
}

/* The release of a Q press the session took. It arrives here already marked
 * as taken (the key's press was consumed), so it is read before that mark. */
static int xpp_focal_q_released(unsigned int key, unsigned int phase)
{
    if (key != XPP_KEY_K_Q || phase != X70_MENU_KEY_RELEASE || !xpp_focal_q_owned.q_down) return 0;
    const int tap =
        FM_FocalHost_timestampMs() - xpp_focal_q_owned.q_pressed_ms < XPP_FOCAL_Q_HOLD_MS;
    xpp_focal_q_hold_stop();
    if (tap && xpp_focal_q_session()) xpp_focal_q_end(XPP_Q_REASON_CLOSE);
    return 1;
}

static int xpp_focal_q_editor_key(unsigned int key, unsigned int phase)
{
    if (!xpp_focal_q_owned.queued && xpp_focal_qedit_tab_key(key, phase)) return 1;
    unsigned int command, reason;
    /* The table a queued step leads to is not known yet: only moves may wait. */
    const int waiting = xpp_focal_q_owned.queued != 0;
    switch (xpp_q_editor_key_action(key, phase, xpp_focal_q_choices(), &command, &reason)) {
    case XPP_Q_KEY_STOCK:
        if (input_record_mode != xpp_focal_q_owned.mode) FM_FocalHost_schedule();
        return -1;
    case XPP_Q_KEY_LEAVE:
        xpp_focal_q_owned.discard = xpp_q_key_mode_control(key) != 0;
        xpp_focal_q_end(XPP_Q_REASON_CLOSE);
        return 0;
    case XPP_Q_KEY_COMMAND:
        if (!waiting || reason == XPP_Q_REASON_STEP)
            xpp_focal_q_step(command | reason << XPP_Q_REASON_SHIFT);
        return 1;
    case XPP_Q_KEY_CLOSE:
        if (waiting) return 1;
        if (xpp_focal_q_owned.from_q) xpp_focal_q_switch(XPP_Q_NEXT_Q, XPP_Q_REASON_REVERT);
        else xpp_focal_q_end(XPP_Q_REASON_REVERT);
        return 1;
    default:
        return 1;
    }
}

/* -1 when the key is not the session's. */
static int xpp_focal_q_session_key(unsigned int key, unsigned int phase)
{
    unsigned int command, reason;
    if (xpp_focal_open && xpp_focal_q_owned.open && xpp_focal_q_owned.next != XPP_Q_NEXT_NONE) {
        /* Between two transactions: only the controls that leave Q do anything. */
        switch (xpp_q_editor_key_action(key, phase, 0, &command, &reason)) {
        case XPP_Q_KEY_STOCK: return -1;
        case XPP_Q_KEY_LEAVE: xpp_focal_close(); return 0;
        default: return 1;
        }
    }
    if (xpp_focal_q_editor_session()) return xpp_focal_q_editor_key(key, phase);
    if (!xpp_focal_q_session()) return -1;
    switch (xpp_q_key_action(key, phase, xpp_focal_q_tone_tile(), &command)) {
    case XPP_Q_KEY_STOCK:
        if (input_record_mode != xpp_focal_q_owned.mode) FM_FocalHost_schedule();
        return -1;
    case XPP_Q_KEY_LEAVE:
        xpp_focal_q_end(XPP_Q_REASON_LEAVE);
        return 0;
    case XPP_Q_KEY_COMMAND:
        xpp_focal_q_hold_stop();
        xpp_focal_q_step(command);
        return 1;
    case XPP_Q_KEY_CLOSE:
        xpp_focal_q_end(XPP_Q_REASON_CLOSE);
        return 1;
    case XPP_Q_KEY_Q_DOWN:
        xpp_focal_q_hold_stop();
        xpp_focal_q_owned.q_down = 1;
        xpp_focal_q_owned.q_pressed_ms = FM_FocalHost_timestampMs();
        xpp_focal_q_timer(XPP_FOCAL_Q_EDIT_HOLD_MS);
        return 1;
    case XPP_Q_KEY_Q_UP: /* xpp_focal_q_released took a session press's release */
    case XPP_Q_KEY_SWALLOW:
    default:
        return 1;
    }
}
#endif

static struct XppHeldList xpp_focal_held_list;

static enum XppHeldListScreen xpp_focal_held_list_screen(void)
{
    if (menu_open) return FM_XppFocal_fnListTable(menu_node.table, menu_node.key) ?
        XPP_HELD_LIST_OPEN : XPP_HELD_LIST_ELSEWHERE;
    /* Stock enters the set-up mode about 0.4 s before the list is up. */
    return ui_mode == XPP_UI_MODE_REC ? XPP_HELD_LIST_SHOOTING :
        ui_mode == XPP_UI_MODE_SETUP_REC ? XPP_HELD_LIST_OPEN : XPP_HELD_LIST_ELSEWHERE;
}

static int xpp_focal_key__crumbed(unsigned int key, unsigned int phase, int taken)
{
    struct Focal_Event event;
    unsigned int app_key;
    unsigned int injected_now = xpp_menu_injected_keys;
    int is_injected = injected_now != xpp_focal_seen_injected_keys;
    int mapped = Focalized_inputEvent(key, phase, &event);
    /* A focus move starts its motion when the key reaches Focal. */
    if (mapped) event.time_ms = FM_FocalHost_timestampMs();
    xpp_focal_seen_injected_keys = injected_now;
    if (!is_injected) {
        const unsigned int repeat_key = __atomic_load_n(&xpp_focal_repeat_key, __ATOMIC_ACQUIRE);
        if (repeat_key) {
            if (phase == X70_MENU_KEY_RELEASE && key == repeat_key)
                xpp_focal_repeat_stop();
            else if (phase == X70_MENU_KEY_PRESS && (mapped || xpp_focal_is_control(key)))
                xpp_focal_repeat_stop();
            else if (phase == X70_MENU_KEY_REPEAT && key == repeat_key) {
                __atomic_store_n(&xpp_focal_repeat_alive_ms, FM_FocalHost_timestampMs(), __ATOMIC_RELEASE);
                return 1;
            }
        }
    }
    /* Stock's queued close keys are stock's (Focal would take LEFT as a rail
     * move). Meanwhile a camera button press (a quick MENU) would reach
     * stock between them; it is dropped. Releases and stock's own events
     * (a mode switch back from SET-UP) pass. */
    if (xpp_focal_close_queued &&
        FM_FocalHost_timestampMs() - xpp_focal_close_queued_ms <= XPP_FOCAL_CLOSE_QUEUED_MS) {
        if (is_injected && xpp_focal_tap.kind != XPP_FOCAL_TAP_CLOSE) return 0;
        if (!is_injected && phase == X70_MENU_KEY_PRESS && xpp_focal_is_control(key)) return 1;
    }
    if (!is_injected && xpp_focal_repeat_waits(phase)) return 1;
    if (is_injected) {
        if (xpp_focal_drop_injected_code && key == xpp_focal_drop_injected_code) {
            if (phase == X70_MENU_KEY_RELEASE) xpp_focal_drop_injected_code = 0;
            return 1;
        }
        if (xpp_focal_tap.in_flight && key == xpp_focal_tap.sent_code) {
            if (phase == X70_MENU_KEY_PRESS) {
                xpp_focal_tap.press_seen = 1;
                if (xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN && xpp_focal_tap.ok_sent)
                    xpp_focal_tap_ok_ms = FM_FocalHost_timestampMs() | 1u;
            } else if (phase == X70_MENU_KEY_RELEASE) {
                xpp_focal_tap.release_seen = 1;
                if (xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN) xpp_focal_tap_disarm();
                FM_FocalHost_schedule();
            }
        }
        /* Hardware command dial detents deliver only a press event (flags=0).
         * Consume the synthetic release that lib/menu's key injector pairs with it. */
        if (phase == X70_MENU_KEY_RELEASE &&
            (key == XPP_KEY_CMD_LEFT || key == XPP_KEY_CMD_RIGHT))
            return 1;
    } else if (phase == X70_MENU_KEY_REPEAT && xpp_focal_held_key == key &&
               (xpp_focal_is_activate(key) || xpp_focal_is_right(key)) && xpp_focal_tap_holds_page()) {
        return 1;
    } else if (phase == X70_MENU_KEY_PRESS && (mapped || xpp_focal_is_control(key)) &&
               xpp_focal_tap.kind != XPP_FOCAL_TAP_NONE && xpp_focal_tap.kind != XPP_FOCAL_TAP_REFUSED &&
               !(xpp_focal_own_ready && xpp_focal_tap.kind == XPP_FOCAL_TAP_PARK)) {
        /* A physical key cancels a handoff; parking continues under Focal's
         * own navigation (a tab change restarts it). */
        xpp_focal_tap_cancel(1);
    }
    ++FM_XppFocal_probe.key_events;
    FM_XppFocal_probe.last_key = key;
    FM_XppFocal_probe.last_phase = phase;
    FM_XppFocal_probe.last_mode = ui_mode;
    if (mapped || xpp_focal_is_control(key)) {
        ++FM_XppFocal_probe.control_events;
        FM_XppFocal_probe.last_control_serial = FM_XppFocal_probe.key_events;
        FM_XppFocal_probe.last_control_key = key;
        FM_XppFocal_probe.last_control_phase = phase;
        if (phase == X70_MENU_KEY_RELEASE) {
            FM_XppFocal_probe.last_control_release_serial = FM_XppFocal_probe.key_events;
            FM_XppFocal_probe.last_control_release_key = key;
            FM_XppFocal_probe.last_control_release_phase = phase;
        } else {
            FM_XppFocal_probe.last_control_press_serial = FM_XppFocal_probe.key_events;
            FM_XppFocal_probe.last_control_press_key = key;
            FM_XppFocal_probe.last_control_press_phase = phase;
        }
    }
    if (phase == X70_MENU_KEY_RELEASE) {
        FM_XppFocal_probe.last_release_serial = FM_XppFocal_probe.key_events;
        FM_XppFocal_probe.last_release_key = key;
        FM_XppFocal_probe.last_release_phase = phase;
    } else {
        FM_XppFocal_probe.last_press_serial = FM_XppFocal_probe.key_events;
        FM_XppFocal_probe.last_press_key = key;
        FM_XppFocal_probe.last_press_phase = phase;
    }

    if (!is_injected && xpp_held_list_key(&xpp_focal_held_list, xpp_focal_held_list_screen(),
                                          key, phase, FM_FocalHost_timestampMs())) return 1;

    if (!is_injected && mapped && receive_by_sound_active() &&
        !(event.kind == FOCAL_KEY && event.key == FOCALIZED_KEY_PLAYBACK))
        return Focalized_xt20ReceiveBySoundKey(&event);

    /* The walker's own keys are stock's, whatever Focal holds. */
    if (is_injected && xpp_focal_open && xpp_focal_tap.in_flight && key == xpp_focal_tap.sent_code) {
        xpp_focal_follow();
        return 0;
    }

    if (is_injected && key == XPP_KEY_DISP_B && xpp_focal_confirm_cancel_sent()) {
        if (phase == X70_MENU_KEY_RELEASE) {
            clear_confirmation();
            FM_FocalHost_redraw();
        }
        return 0;
    }

    /* Stock's confirmation dialog is up: its question is the shared window's,
     * and the window's answer is the keys the dialog itself takes. BACK
     * cancels here, so the menu beneath never sees it. Only a key the input
     * profile maps makes an event: an unmapped key (a release carries
     * 0x8000) leaves `event` unset and must not steer the window. */
    if (!is_injected && mapped && xpp_focal_confirm && !xpp_focal_confirm_accepted()) {
        if (event.kind == FOCAL_BACK) {
            xpp_focal_confirm_answer(0);
            return 1;
        }
        if (event.kind == FOCAL_MOVE || event.kind == FOCAL_ACTIVATE) {
            if (xpp_focal_confirm_cancelling()) return 1;
            if (FM_FocalHost_dispatch(&event) && event.kind == FOCAL_ACTIVATE)
                xpp_focal_dispatch_sound();
            return 1;
        }
    }

#ifdef XPP_FOCAL_Q_SESSION
    if (key == XPP_KEY_K_Q && phase != X70_MENU_KEY_REPEAT && xpp_focal_q_owned.q_release) {
        /* The hold opened the page's editor: stock never sees its release. */
        xpp_focal_q_owned.q_release = 0;
        if (phase == X70_MENU_KEY_RELEASE) return 1;
    }
    if (xpp_focal_q_released(key, phase)) return 1;
    if (xpp_focal_q_owned.editor != XPP_Q_EDITOR_NONE && phase == X70_MENU_KEY_PRESS &&
        key < X70_MENU_KEY_NOTIFICATION_MIN)
        xpp_focal_q_owned.editor_ended = key == XPP_KEY_DISP_B || key == XPP_KEY_K_Q;
    if (!taken) {
        const int answer = xpp_focal_q_session_key(key, phase);
        if (answer >= 0) return answer;
    }
#endif

    /* A press begun on Focal's Q grid belongs to that grid until release.
     * Stock starts its custom-settings dialog from the down edge, so only
     * replay a complete short press once we know it was a tap. */
    if (!is_injected && key == XPP_KEY_K_Q) {
        if (phase == X70_MENU_KEY_PRESS)
            xpp_focal_q_press_owned = xpp_focal_open && xpp_focal_q_mode && !xpp_focal_hidden && menu_open;
        if (xpp_focal_q_press_owned) {
            if (phase == X70_MENU_KEY_PRESS) xpp_focal_q_press_ms = FM_FocalHost_timestampMs();
            if (phase == X70_MENU_KEY_RELEASE) {
                xpp_focal_q_press_owned = 0;
                if (xpp_focal_open && xpp_focal_q_mode && !xpp_focal_hidden && menu_open &&
                    FM_FocalHost_timestampMs() - xpp_focal_q_press_ms <
                        XPP_FOCAL_Q_HOLD_MS)
                    (void)xpp_menu_post_key(XPP_KEY_K_Q);
            }
            return 1;
        }
    }

    if (phase == X70_MENU_KEY_RELEASE && xpp_focal_held_key == key) return 1;
    if (xpp_focal_open && xpp_focal_native_dialog()) {
        xpp_focal_follow();
        return taken;
    }

    if (FM_FEATURE_HIDDEN()) {
        xpp_focal_pending = 0;
        xpp_focal_pending_key = 0;
        xpp_focal_close();
        return taken;
    }

    if (!xpp_focal_open) {
        const int released = phase == X70_MENU_KEY_RELEASE && xpp_focal_pending_key == key;
        /* Stock's notifications (the settings display posts one after another
         * during the hold) arrive as presses: only a camera key ends the wait. */
        if (released || (phase == X70_MENU_KEY_PRESS && key < X70_MENU_KEY_NOTIFICATION_MIN))
            xpp_focal_pending_key = 0;
        if (!FM_XppFocal_probe.registered || FM_XppFocal_probe.error || ui_mode != XPP_UI_MODE_REC ||
            (!released && !Focalized_inputEntersMenu(key, phase, FOCALIZED_INPUT_SHOOTING)) ||
            !x70_menu_rec_without_active_menu()) {
            if (taken) ++FM_XppFocal_probe.closed_consumed;
            /* A function button opens stock's own FILM SIMULATION or WHITE
             * BALANCE selector without telling the page: step once shortly
             * after any shooting key so the page can take that selector. */
            if (phase == X70_MENU_KEY_PRESS && !is_injected && ui_mode == XPP_UI_MODE_REC)
                xpp_focal_tap_arm(XPP_FOCAL_FN_POLL_MS);
            return taken;
        }
        /* Option B: MENU goes on to stock, which opens its menu; the page then
         * opens over it (xpp_focal_step) and takes the keys while it is open.
         * Opening after stock keeps stock's menu on its own timing: opening
         * the page first delayed it by about 55M instructions in the emulator. */
        if (!released && key != XPP_KEY_K_Q) xpp_focal_pending_key = key;
        if (!xpp_focal_pending || released) {
            xpp_focal_return_to_menu = 0;
            xpp_focal_pending = 1;
            xpp_focal_pending_since = FM_FocalHost_timestampMs();
            /* Q's held press opens the Q editor; MENU opens its tab list at once. */
            xpp_focal_pending_ms = key == XPP_KEY_K_Q ? XPP_FOCAL_PENDING_Q_MS : XPP_FOCAL_PENDING_MS;
            xpp_focal_entry_begin(0, 0);
            if (key == XPP_KEY_K_Q)
                xpp_focal_entry_arm_q();
        }
        FM_FocalHost_schedule();
        return 0;
    }

    /* The page is leaving with stock's Fn selector, or a route-owned row's
     * choices screen is being popped: nothing is drawn and the keys are
     * stock's until that screen is gone. */
    if (xpp_focal_fn_closing || xpp_focal_route_closing) return taken;
    if (FM_ReportFocalInputOwned && FM_ReportFocalInputOwned()) return taken;

    if ((editor_play || recipe_editor_active()) && !is_injected && recipe_editor_leaves(key)) return taken;
    if (editor_play && !is_injected) {
        if (!mapped || event.kind != FOCAL_KEY || event.key != FOCALIZED_KEY_CAPTURE) return 1;
        if (editor_play >= EDITOR_SHOOT_CLOSING) return 1;      /* on its way there */
        FM_FocalEditorLive_dropPlay();
        if (editor_play == EDITOR_PLAY_CLOSING) {               /* a half-press wins */
            editor_play = EDITOR_SHOOT_CLOSING;
            editor_play_since = FM_FocalHost_timestampMs();
            return 1;
        }
        FM_XppGL_cancelPlayback();
        xpp_focal_close();
        return 0;
    }

    /* The editor has closed but its last edit is not set yet: a change in the menu now would be lost. */
    if (FM_FocalEditorLive_closed && !FM_FocalEditorLive_closed() && !recipe_editor_active() && !is_injected &&
        !recipe_editor_leaves(key) && !(mapped && event.kind == FOCAL_KEY && event.key == FOCALIZED_KEY_CAPTURE)) {
        if (mapped && event.kind == FOCAL_KEY && event.key == FOCALIZED_KEY_PLAYBACK && phase == X70_MENU_KEY_PRESS)
            editor_play_begin();
        return 1;
    }

    /* The recipe editor takes every key, also releases (AF-L and DEL are held there). A half-press or
     * PLAY keeps the edit and is stock's. */
    if (recipe_editor_active() && !is_injected && !(FM_RecipeQr_visible && FM_RecipeQr_visible())) {
        if (mapped && event.kind == FOCAL_KEY &&
            (event.key == FOCALIZED_KEY_CAPTURE || event.key == FOCALIZED_KEY_PLAYBACK)) {
            if (phase != X70_MENU_KEY_PRESS) return event.key == FOCALIZED_KEY_PLAYBACK ? 1 : taken;
            if (event.key == FOCALIZED_KEY_PLAYBACK) {
                /* First the recent photos; PLAY again goes on to playback. */
                if (FM_FocalEditorLive_photos && FM_FocalEditorLive_photos()) FM_FocalHost_redraw();
                else editor_play_begin();
                return 1;
            }
            /* Stock closes its menu for a half-press only now and then: the page does, as after OK. */
            FM_FocalEditorLive_shoot();
            FM_FocalHost_schedule();
            return 1;
        } else {
            (void)FM_FocalEditorLive_key(key, phase);
            FM_FocalHost_redraw();
            return 1;
        }
    }

    /* The native wheel and its ISO AUTO children share stock's key and
     * preview transaction. Follow the cursor after the dispatcher takes it. */
    if (Focalized_xt20NativeFn()) {
        if (!is_injected && mapped && Focalized_xt20NativeFilmFn() &&
            Focalized_xt20ImageQualityFnLutKey(&event)) return 1;
        if (mapped && event.kind == FOCAL_KEY && event.key == FOCALIZED_KEY_PLAYBACK &&
            phase == X70_MENU_KEY_PRESS && !is_injected && menu_open)
            FM_XppGL_preparePlayback();
        xpp_focal_follow();
        if (phase == X70_MENU_KEY_PRESS &&
            (key == XPP_KEY_DISP_B || xpp_focal_is_left(key) || xpp_focal_is_activate(key)) &&
            Focalized_xt20NativeFnExit(xpp_focal_is_activate(key))) return 1;
        return taken;
    }

    if (Focalized_xt20ImageQualityPageIndex() != 0 &&
        Focalized_xt20InputLeavesLivePicker && Focalized_xt20InputLeavesLivePicker(key, phase)) {
        int fn = Focalized_xt20ImageQualityFn();
        if (Focalized_xt20ImageQualityTreeActive()) Focalized_MenuStack_requestBack();
        (void)Focalized_xt20ImageQualityBack();
        if (fn) FM_XppFocal_closeFnPicker();
        else {
            xpp_focal_route_options_close();
            xpp_focal_follow();
        }
        return 0;
    }
    /* The shared tree's live picker takes its menu keys from the stack. A
     * half-press leaves it as it leaves the body's own picker: the preview
     * ends and stock's menu follows the key out. The LUT list keeps its focus. */
    if (mapped && Focalized_xt20ImageQualityTreeActive()) {
        if (event.kind == FOCAL_KEY && event.key == FOCALIZED_KEY_CAPTURE &&
            phase == X70_MENU_KEY_PRESS) {
            Focalized_xt20ImageQualityKeepLut();
            Focalized_MenuStack_requestBack();
            (void)Focalized_xt20ImageQualityBack();
            xpp_focal_follow();
            return 0;
        }
        if (event.kind != FOCAL_KEY) {
            if (FM_FocalHost_dispatch(&event)) xpp_focal_dispatch_sound();
            return 1;
        }
        return 1;
    }
    if (phase == X70_MENU_KEY_RELEASE) return taken;
    if (phase != X70_MENU_KEY_PRESS && phase != X70_MENU_KEY_REPEAT) return taken;
    if (!mapped) return taken;
    if (!is_injected && phase == X70_MENU_KEY_REPEAT && !xpp_focal_step_ready(event.time_ms))
        return 1;
#if XPP_FOCAL_HAS_TEXT_FIELDS
    if (Focal_TextEntryEvent(&event, FOCALIZED_KEY_QUICK_MENU, 0)) {
        FM_FocalHost_inputSound();
        return 1;
    }
#endif

    const FM_FocalMark before_step = FM_FocalHost_requestedMark();
    if (xpp_focal_menu_key(&event, phase)) {
        xpp_focal_step_record(before_step, event.time_ms);
        unsigned char dir = 0;
        if (!is_injected && phase == X70_MENU_KEY_PRESS &&
            xpp_focal_is_vertical_repeat_key(key, &dir) && xpp_focal_repeat_eligible()) {
            xpp_focal_repeat_pending_key = key;
            xpp_focal_repeat_pending_dir = dir;
            xpp_focal_repeat_pending_ms = event.time_ms;
        }
        return 1;
    }
    if (event.kind == FOCAL_KEY && event.key == FOCALIZED_KEY_PLAYBACK) {
        if (phase == X70_MENU_KEY_PRESS && !is_injected && menu_open &&
            !xpp_focal_q_mode && !xpp_focal_qedit_mode)
            FM_XppGL_preparePlayback();
        /* Stock still owns the menu under our window. Keep the window until
         * stock routes the key, then discard its old menu on retirement. */
        return 0;
    }
    if (FM_RecipeQr_visible && FM_RecipeQr_visible()) {
        if (event.kind == FOCAL_BACK || (event.kind == FOCAL_MOVE && event.direction == FOCAL_LEFT)) {
            FM_RecipeQr_close();
            return 1;
        }
        if (event.kind != FOCAL_KEY) return 1;
        if (event.key == FOCALIZED_KEY_CAPTURE) FM_RecipeQr_close();
    }
    if (!is_injected && menu_open && !ui_mode_pending)
        FM_XppGL_cancelPlayback();

    /* Before the first frame, stock takes keys so the page can follow it.
     * Keep Focal's input ownership while stock parks across a mode switch,
     * including the interval before its first frame on the new scene. */
    const int setup_owned = xpp_focal_own_ready && !xpp_focal_hidden &&
        (xpp_focal_tap.kind == XPP_FOCAL_TAP_PARK || (ui_mode == XPP_UI_MODE_SETUP_REC &&
         FM_XppMenu_tabKey(FM_XppFocal_menuTab()) == XPP_FOCAL_SETUP_TAB_KEY));
    if (setup_owned && phase == X70_MENU_KEY_REPEAT &&
        (xpp_focal_is_activate(key) || xpp_focal_is_right(key))) return 1;
    if (Focalized_xt20KelvinActive() && event.kind != FOCAL_KEY) {
        (void)FM_FocalHost_dispatch(&event);
        return 1;
    }
    if (!FM_XppGL_onScreen() && !setup_owned) {
        if (xpp_focal_tap_holds_page() && (xpp_focal_is_activate(key) || xpp_focal_is_right(key)))
            return 1;
        /* A hidden page has no frame on the LCD either: BACK on stock's
         * confirmation cancels it, and the page returns over the row. */
        if (xpp_focal_confirm && event.kind == FOCAL_BACK) {
            clear_confirmation();
            FM_FocalHost_schedule();
        }
        ++FM_XppFocal_probe.offscreen_keys;
        xpp_focal_own_ready = 0;
        if (Focalized_xt20ImageQualityPageIndex() != 0) (void)Focalized_xt20ImageQualityBack();
        xpp_focal_follow();
        return 0;
    }

    /* Q and Q editor keys are all stock's (tiles, values, slot choices, Q/BACK/S1),
     * except the front dial in Q: stock's Q grid takes the rear dial's detents
     * only (emulator, stock Q grid: front detents neither step the value nor
     * move the focus), so the front dial steps the focused tile through the
     * rear dial's own key, as the value strip's drive does. The tone-curve
     * tile's own filter takes both (the dial picks the axis). */
    if (xpp_focal_q_mode || xpp_focal_qedit_mode ||
        xpp_focal_qedit_at(menu_node.table, menu_node.key)) {
        /* The function list's rows are Focal's while it has tabs. */
        if (!is_injected && xpp_focal_qedit_tab_key(key, phase)) return 1;
        if (event.kind == FOCAL_KEY && event.key == FOCALIZED_KEY_CAPTURE && !menu_open)
            xpp_focal_close();
        else if (xpp_focal_q_mode && !is_injected && phase == X70_MENU_KEY_PRESS &&
                 (key == XPP_KEY_CMD2_R || key == XPP_KEY_CMD2_L) &&
                 FM_XppFocal_qContent() &&
                 !FM_XppFocal_qContent()->held[FM_XppFocal_qContent()->focused] &&
                 !(&FM_ToneCurve_quick && xpp_menu_quick_selected(&FM_ToneCurve_quick))) {
            Focalized_qAdjust(key == XPP_KEY_CMD2_R ? 1 : -1);
            xpp_focal_follow();
            return 1;
        } else
            xpp_focal_follow();
        return 0;
    }

    if (xpp_focal_film_editor_active()) {
        if (FM_XppFocal_BodyFilmEditorEvent) FM_XppFocal_BodyFilmEditorEvent(&event);
        if (event.kind == FOCAL_KEY && event.key == FOCALIZED_KEY_CAPTURE) {
            if (Focalized_xt20FilmEditorClose) Focalized_xt20FilmEditorClose();
            return 0;
        }
        FM_FocalHost_redraw();
        return 1;
    }

    /* The tone-curve mod's page over live view: its own keys, as the live picker's. */
    if (xpp_focal_tone_curve_active()) {
        if (event.kind == FOCAL_KEY && event.key == FOCALIZED_KEY_CAPTURE) {
            xpp_focal_close();
            return 0;
        }
        if (event.kind == FOCAL_BACK) {
            Focalized_xt20ToneCurveBack();
            return 1;
        }
        if (event.kind == FOCAL_ACTIVATE) {
            Focalized_xt20ToneCurveApply();
            return 1;
        }
        if (event.kind == FOCAL_MOVE) {
            if (event.direction == FOCAL_LEFT || event.direction == FOCAL_RIGHT)
                Focalized_xt20ToneCurveMove(event.direction == FOCAL_LEFT ? 0u : 1u);
            else if (event.dial == FOCAL_DIAL_FRONT)  /* front dial: HIGHLIGHTS */
                Focalized_xt20ToneCurveStepItem(0u, event.direction == FOCAL_UP ? 1 : -1);
            else if (event.direction == FOCAL_UP || event.direction == FOCAL_DOWN)
                Focalized_xt20ToneCurveStep(event.direction == FOCAL_UP ? 1 : -1);
            FM_FocalHost_redraw();
            return 1;
        }
        if (event.kind == FOCAL_ADJUST) {
            /* The rear dial: SHADOWS. Right lowers the value, as the front dial
             * does and as both do on the Q menu's tile. */
            if (event.dial == FOCAL_DIAL_REAR)
                Focalized_xt20ToneCurveStepItem(1u, -event.amount);
            else
                Focalized_xt20ToneCurveStep(event.amount);
            FM_FocalHost_redraw();
            return 1;
        }
        return 1;
    }

    /* Restore before stock handles the shutter half-press. From stock's Fn
     * selector the half-press leaves that selector too, as stock's own does. */
    if (Focalized_xt20ImageQualityPageIndex() != 0 &&
        event.kind == FOCAL_KEY && event.key == FOCALIZED_KEY_CAPTURE) {
        int fn = Focalized_xt20ImageQualityFn();
        Focalized_xt20ImageQualityKeepLut();
        (void)Focalized_xt20ImageQualityBack();
        if (fn) {
            FM_XppFocal_closeFnPicker();
            return 1;
        }
        xpp_focal_follow();
        return 0;
    }

    if (Focalized_xt20ImageQualityPageIndex() != 0) {
        /* The exits of the picker stock's Fn selector opened also close that
         * selector: the choice or the restore runs first, with stock's menu
         * still open as its setter needs, then one BACK of stock's own leaves
         * the selector and the shooting screen comes back. */
        const int white_balance = Focalized_xt20ImageQualityKind() == 1u;
        if (Focalized_xt20ImageQualityShiftActive()) {
            if (event.kind == FOCAL_BACK) {
                xpp_focal_live_back();
                return 1;
            }
            if (event.kind == FOCAL_ACTIVATE) {
                const int fn = Focalized_xt20ImageQualityFn();
                if (Focalized_xt20ImageQualityShiftApply()) xpp_focal_live_redraw();
                if (fn) FM_XppFocal_closeFnPicker();
                return 1;
            }
            if (event.kind == FOCAL_MOVE) {
                if (Focalized_xt20ImageQualityShiftMove((int)event.direction))
                    xpp_focal_input_sound();
                FM_FocalHost_redraw();
                return 1;
            }
            /* The dials move nothing on the grid, nor on the menu under it. */
            return 1;
        }
        if (event.kind == FOCAL_BACK) {
            xpp_focal_live_back();
            return 1;
        }
        if (event.kind == FOCAL_MOVE && event.direction == FOCAL_LEFT) {
            /* The stock selector's SET key. */
            xpp_focal_live_apply();
            return 1;
        }
        if (event.kind == FOCAL_MOVE && (event.direction == FOCAL_UP || event.direction == FOCAL_DOWN)) {
            Focalized_xt20ImageQualityMove(event.direction == FOCAL_UP ? -1 : 1);
            ++xpp_focal_live_serial;
            xpp_focal_live_redraw();
            return 1;
        }
        if (event.kind == FOCAL_ADJUST) {
            Focalized_xt20ImageQualityMove(event.amount);
            ++xpp_focal_live_serial;
            xpp_focal_live_redraw();
            return 1;
        }
        if (event.kind == FOCAL_MOVE && event.direction == FOCAL_RIGHT) {
            if (white_balance) xpp_focal_live_open_shift();
            return 1;
        }
        if (event.kind == FOCAL_ACTIVATE) {
            if (white_balance) {
                xpp_focal_live_open_shift();
                return 1;
            }
            xpp_focal_live_apply();
            return 1;
        }
        return 1;
    }

    if (event.kind == FOCAL_KEY) {
        app_key = event.key;
        if (app_key == FOCALIZED_KEY_QUICK_MENU ||
            app_key == FOCALIZED_KEY_QUICK_MENU_RELEASE) return 1;
        /* S1 goes to stock; the page follows it out of its menu. */
        if (app_key == FOCALIZED_KEY_CAPTURE) {
            if (menu_open) xpp_focal_follow();
            /* While stock switches onto SET-UP it drops this key and opens its
             * menu afterwards: the page waits for that menu and closes it. */
            else if (xpp_focal_stock_seen && (ui_mode_pending == XPP_UI_MODE_SETUP_REC ||
                                              ui_mode == XPP_UI_MODE_SETUP_REC)) xpp_focal_close_stock();
            else xpp_focal_close();
            return 0;
        }
        /* The MY menu's buttons: the X-T20 profile makes app keys of AE-L,
         * AF-L, Fn and Delete, and the MY tab's own page takes them from
         * here. No action is attached yet (the MY menu core lands separately),
         * so a press is taken and does nothing; being taken, its release is
         * swallowed by the held key above (as the rear dial's push is), and
         * stock's menu never sees either edge. */
        if (app_key == FOCALIZED_KEY_AE_LOCK || app_key == FOCALIZED_KEY_AF_LOCK ||
            app_key == FOCALIZED_KEY_FN1 || app_key == FOCALIZED_KEY_DELETE) return 1;
        return taken;
    }
    if (xpp_focal_confirm && event.kind == FOCAL_BACK) {
        /* BACK cancels stock's dialog: the page returns over the row it was
         * opened from (stock's node never moved). */
        clear_confirmation();
        FM_FocalHost_schedule();
    }
    /* X70 model: Focal's own value list takes the keys while it is open. */
    if (!xpp_focal_hidden && FM_XppFocal_menuOwnOption()) {
        const unsigned int focus = FM_XppFocal_menuOwnOptionRow();
        switch (event.kind) {
        case FOCAL_MOVE:
            if (event.direction == FOCAL_UP || event.direction == FOCAL_DOWN) {
                FM_XppFocal_menuOwnOptionFocus(FM_XppFocal_ownListStep(
                    focus, event.direction == FOCAL_UP ? -1 : 1));
                xpp_focal_input_sound();
                xpp_focal_step_record(before_step, event.time_ms);
                unsigned char dir = 0;
                if (!is_injected && phase == X70_MENU_KEY_PRESS &&
                    xpp_focal_is_vertical_repeat_key(key, &dir) && xpp_focal_repeat_eligible()) {
                    xpp_focal_repeat_pending_key = key;
                    xpp_focal_repeat_pending_dir = dir;
                    xpp_focal_repeat_pending_ms = event.time_ms;
                }
            } else if (event.direction == FOCAL_LEFT) {
                if (FM_XppFocal_ownListKeepOnExit(focus))
                    xpp_focal_own_option_choose(focus);
                else
                    xpp_focal_own_option_close();
            } else {
                xpp_focal_own_option_choose(focus);
            }
            return 1;
        case FOCAL_ADJUST:
            FM_XppFocal_menuOwnOptionFocus(FM_XppFocal_ownListStep(
                focus, event.amount < 0 ? -1 : 1));
            xpp_focal_input_sound();
            return 1;
        case FOCAL_ACTIVATE:
            xpp_focal_own_option_choose(focus);
            return 1;
        case FOCAL_BACK:
            xpp_focal_own_option_close();
            return 1;
        default:
            return 1;
        }
    }
    /* X70 model: a section page Focal owns takes the keys the same way. */
    if (xpp_focal_own_ready && !xpp_focal_hidden && FM_XppFocal_menuSectionActive() &&
        !FM_XppFocal_menuTopLevel()) {
        /* MY MENU SETTING's pages only look like Focal sections: stock's tables
         * and lib/menu's merged rows own them. Stock moves the cursor (and
         * reorders RANK ITEMS the moment UP or DOWN is pressed), and lib/menu
         * keys the merged rows - a mod candidate's position step, a mod row's
         * rank move and its instant removal. So the arrows and OK go to stock
         * there; Focal draws what stock's state says. The test is on stock's
         * own current table: these pages are driven by taps, and the model's
         * child level is not always set on them. */
        if (FM_XppFocal_myMenuList(menu_node.table) &&
            (event.kind == FOCAL_ACTIVATE ||
             (event.kind == FOCAL_MOVE && (event.direction == FOCAL_UP ||
                                           event.direction == FOCAL_DOWN)))) {
            xpp_focal_follow();
            return 0;
        }
        switch (event.kind) {
        case FOCAL_MOVE:
            if (event.direction == FOCAL_LEFT) {
                xpp_focal_own_section_back();
                return 1;
            }
            if (event.direction == FOCAL_RIGHT) {
                xpp_focal_own_section_activate();
                return 1;
            }
            /* Up, down and the dial step the page's focus. */
            /* fall through */
        case FOCAL_ADJUST: {
            int step = event.kind == FOCAL_ADJUST ? (event.amount < 0 ? -1 : 1) :
                (event.direction == FOCAL_UP ? -1 : 1);
            if (FM_XppFocal_menuSectionMove(step))
                (void)FM_XppFocal_menuSectionSync();
            xpp_focal_input_sound();
            return 1;
        }
        case FOCAL_ACTIVATE:
            xpp_focal_own_section_activate();
            return 1;
        case FOCAL_BACK:
            xpp_focal_own_section_back();
            return 1;
        default:
            return 1;
        }
    }
    /* X70 model: Focal's rail and rows take the D-pad, the dials, OK and BACK. */
    if (xpp_focal_own_ready && !xpp_focal_hidden && FM_XppFocal_menuTopLevel()) {
        const int rail = FM_XppFocal_menuRailFocused();
        switch (event.kind) {
        case FOCAL_MOVE:
            if (event.direction == FOCAL_UP || event.direction == FOCAL_DOWN) {
                if (xpp_focal_tap.kind == XPP_FOCAL_TAP_PARK) xpp_focal_tap.open_on_focus = 0;
                FM_XppFocal_menuMove(event.direction == FOCAL_UP ? -1 : 1);
                if (rail) xpp_focal_steer_tab();
            } else if (event.direction == FOCAL_LEFT) {
                if (xpp_focal_tap.kind == XPP_FOCAL_TAP_PARK) xpp_focal_tap.open_on_focus = 0;
                if (!FM_XppFocal_menuFocusRail(1)) return 1;
            } else if (rail) {
                if (!FM_XppFocal_menuFocusRail(0)) return 1;
                xpp_focal_steer_now();
            } else {
                xpp_focal_own_activate();
                return 1;
            }
            xpp_focal_input_sound();
            return 1;
        case FOCAL_ADJUST:
            if (xpp_focal_tap.kind == XPP_FOCAL_TAP_PARK) xpp_focal_tap.open_on_focus = 0;
            FM_XppFocal_menuTabStep(event.amount < 0 ? -1 : 1);
            xpp_focal_steer_tab();
            xpp_focal_input_sound();
            return 1;
        case FOCAL_ACTIVATE:
            if (rail) {
                if (FM_XppFocal_menuFocusRail(0)) xpp_focal_input_sound();
                xpp_focal_steer_now();
                return 1;
            }
            xpp_focal_own_activate();
            return 1;
        case FOCAL_BACK:
            xpp_focal_steer_pending = 0;
            if (menu_open && !ui_mode_pending && menu_node.key == XPP_FOCAL_MENU_TAB_LIST_KEY &&
                (xpp_focal_tap.kind == XPP_FOCAL_TAP_NONE || xpp_focal_tap.kind == XPP_FOCAL_TAP_REFUSED)) {
                xpp_focal_close_requested();
                xpp_focal_follow();
                return 0;
            }
            xpp_focal_close_stock();
            return 1;
        default:
            break;
        }
    }

    if (!xpp_focal_own_ready && !xpp_focal_hidden && FM_XppFocal_myMenuList(menu_node.table)) {
        /* The native editors can change a candidate's check state or row
         * order while their table and cursor remain the same. */
        FM_XppFocal_menuInvalidate();
        FM_FocalHost_redraw();
        xpp_focal_follow();
        return 0;
    }

    if (!xpp_focal_own_ready && !xpp_focal_hidden &&
        (event.kind == FOCAL_ACTIVATE ||
         (event.kind == FOCAL_MOVE && event.direction == FOCAL_RIGHT)) &&
        xpp_focal_page_choice(xpp_menu_current_visible_cursor()))
        return 1;

    /* OK on White Balance or Film Simulation opens the page's own choices. */
    if (event.kind == FOCAL_ACTIVATE && !xpp_focal_hidden && !FM_XppFocal_menuRailFocused()) {
        int setting = xpp_focal_edited_setting(
            xpp_focal_focused_image_property());
        if (setting >= 0 && Focalized_xt20ImageQualityActivate((unsigned int)setting) > 0) {
            ++xpp_focal_live_serial;
            FM_FocalHost_redraw();
            return 1;
        }
    }
    /* Everything else is stock's menu: the arrows, the dials, OK on other rows
     * (stock opens their screens) and BACK. The page shows where stock goes
     * (xpp_focal_sync) and closes when stock leaves its menu. */
    xpp_focal_follow();
    return 0;
}
static int xpp_focal_key(unsigned int key, unsigned int phase, int taken)
{
    int result; xt20_crumb(1u, 0u); result = xpp_focal_key__crumbed(key, phase, taken); xt20_crumb(1u, 1u); return result;
}

static void xpp_focal_key_result(unsigned int key, unsigned int phase, int consumed)
{
    ++FM_XppFocal_probe.key_results;
    FM_XppFocal_probe.last_consumed = consumed != 0;
    if (FM_XppFocal_probe.last_control_serial == FM_XppFocal_probe.key_events &&
        FM_XppFocal_probe.last_control_key == key &&
        FM_XppFocal_probe.last_control_phase == phase) {
        FM_XppFocal_probe.last_control_consumed = consumed != 0;
        if (phase == X70_MENU_KEY_RELEASE &&
            FM_XppFocal_probe.last_control_release_serial == FM_XppFocal_probe.key_events &&
            FM_XppFocal_probe.last_control_release_key == key)
            FM_XppFocal_probe.last_control_release_consumed = consumed != 0;
        else if (phase != X70_MENU_KEY_RELEASE &&
            FM_XppFocal_probe.last_control_press_serial == FM_XppFocal_probe.key_events &&
            FM_XppFocal_probe.last_control_press_key == key)
            FM_XppFocal_probe.last_control_press_consumed = consumed != 0;
    }
    if (phase == X70_MENU_KEY_PRESS && consumed) {
        xpp_focal_held_key = key;
        if (xpp_focal_repeat_pending_key == key)
            xpp_focal_repeat_start(key, xpp_focal_repeat_pending_dir, xpp_focal_repeat_pending_ms);
    }
    xpp_focal_repeat_pending_key = 0;
    if (phase == X70_MENU_KEY_RELEASE && xpp_focal_held_key == key) {
        xpp_focal_held_key = 0;
        if (__atomic_load_n(&xpp_focal_repeat_key, __ATOMIC_ACQUIRE) == key)
            xpp_focal_repeat_stop();
    }
    if (key == XPP_KEY_K_Q && phase == X70_MENU_KEY_PRESS && consumed)
        ++FM_XppFocal_probe.quick_menu_consumed;
    if (key == XPP_KEY_S1 && phase == X70_MENU_KEY_PRESS && !consumed)
        ++FM_XppFocal_probe.capture_passes;
    if (key == XPP_KEY_K_PLAY && phase == X70_MENU_KEY_PRESS && !consumed)
        ++FM_XppFocal_probe.playback_passes;
}

/* Read the stock menu tabs once, from the first step, on a stack of the
 * mod's own: the stock readers this calls over the shared menu library's
 * relocated tables then run with the stack pointer in mod data, which the
 * audit attributes to mod execution. Read at start-up on the stock UI task's
 * stack (or on the runtime's reserved host stack, outside the mod's data
 * objects) they count as stock code reading mod data. Filled with 0x5a so
 * tests can measure its depth. */
enum { XPP_FOCAL_PREPARE_STACK_WORDS = 1536 }; /* 6 KiB */
unsigned int FM_XppFocal_prepareStack[XPP_FOCAL_PREPARE_STACK_WORDS] __attribute__((aligned(8)));

/* Its later users, the recipe editor and the film editor, run on the UI task too. One of them can call the other,
 * which then goes on where it is. */
void FM_XppFocal_onPrepareStack(void (*work)(void *), void *context)
{
    static unsigned char used;
    if (used) { work(context); return; }
    used = 1;
    FM_Tasks_callOnStack(FM_XppFocal_prepareStack + XPP_FOCAL_PREPARE_STACK_WORDS, work, context);
    used = 0;
}

/* A mod's native menu route has stock's menu open and no page follows it yet. */
int xpp_focal_route_entry_due(void)
{
    return !xpp_focal_open && menu_open && ui_mode == XPP_UI_MODE_REC && !xpp_focal_pending &&
        FM_XppFocal_probe.registered && !FM_XppFocal_probe.error && !FM_FocalHost_failed() &&
        !FM_FEATURE_HIDDEN() && xpp_menu_route_owned && xpp_menu_route_owned();
}

static void xpp_focal_menu_prepare_on_stack__crumbed(void *unused)
{
    (void)unused;
    (void)FM_XppFocal_menuModelPrepare();
}
static void xpp_focal_menu_prepare_on_stack(void *unused)
{
    xt20_crumb(3u, 0u); xpp_focal_menu_prepare_on_stack__crumbed(unused); xt20_crumb(3u, 1u);
}

static void xpp_focal_menu_prepare(void)
{
    static unsigned int prepared;
    if (prepared) return;
    prepared = 1;
    memset(FM_XppFocal_prepareStack, 0x5a, sizeof FM_XppFocal_prepareStack);
    FM_XppFocal_onPrepareStack(xpp_focal_menu_prepare_on_stack, 0);
}

static enum FM_FocalStep xpp_focal_step__crumbed(void)
{
    ++FM_XppFocal_probe.root_steps;
    xpp_focal_menu_prepare();
    editor_play_step();
#ifdef XPP_FOCAL_Q_SESSION
    xpp_focal_q_session_step();
#endif
    if (FM_FEATURE_HIDDEN()) {
        xpp_focal_pending = 0;
        xpp_focal_pending_key = 0;
        xpp_focal_entry_cancel();
        xpp_focal_close();
        FM_XppFocal_probe.step_open = 0;
        return FM_FOCAL_IDLE;
    }
    {
        const void *table = menu_node.table;
        const unsigned int key = menu_node.key;
        /* Stock's Q editor can open in SETUP_REC (ui_mode 5) without an armed
         * xpp_focal_pending flag (for example after SET-UP closed Focal or via held Q).
         * Open over it when menu_open is set, in REC or SETUP_REC only. */
        if (xpp_focal_qedit_can_enter(table, key)) {
            /* The physical hold used part of the entry budget. Start the
             * editor's first-frame wait when its native table is ready. */
            xpp_focal_entry_begin(0, 0);
            xpp_focal_entry_arm_q();
            xpp_focal_pending = 0;
            xpp_focal_open_page();
        }
        if (xpp_focal_q_can_enter(table, key)) {
            xpp_focal_q_reopen_since = 0;
            xpp_focal_entry_begin(0, 0);
            xpp_focal_entry_arm_q();
            xpp_focal_pending = 0;
            xpp_focal_open_page();
        }
        /* Stock left its menu and a function button opened a selector before
         * the page had followed (up to XPP_FOCAL_SWITCHING_MS after the Q
         * editor or SET-UP): that page is over, the selector gets its own. */
        if (xpp_focal_open && xpp_focal_closing && menu_open && ui_mode == XPP_UI_MODE_REC &&
            !Focalized_xt20NativeFn() && !Focalized_xt20ImageQualityFn() &&
            Focalized_xt20ImageQualityFnSelector(table, key)) {
            xpp_focal_closing = 0;
            xpp_focal_close();
        }
        /* Open straight on the live picker over stock's Fn selector. */
        const int setting = xpp_focal_fn_entry_selector(table, key);
        if (setting > 0) {
            xpp_focal_entry_begin(table, key);
            xpp_focal_open_page();
            if (Focalized_xt20ImageQualityFnOpen(table, (unsigned int)setting) > 0) {
                ++xpp_focal_live_serial;
                FM_FocalHost_redraw();
            } else {
                xpp_focal_close();
            }
        }
    }
    if (xpp_focal_open && Focalized_xt20NativeFn()) {
        int changed = menu_open && ui_mode == XPP_UI_MODE_REC ?
            Focalized_xt20NativeFnSync() : -1;
        if (changed < 0 && Focalized_xt20MenuPicker() && menu_open) {
            (void)Focalized_xt20ImageQualityBack();
            FM_XppFocal_menuInvalidate();
            xpp_focal_follow();
            FM_FocalHost_redraw();
        } else if (changed < 0) {
            if (Focalized_xt20NativeFilmFn() || FM_xpp_window_panel() == FM_XPP_PANEL_EVF)
                FM_XppGL_stockHandoffReturned();
            xpp_focal_native_handoff_begin();
            xpp_focal_close();
        } else if (changed) {
            ++xpp_focal_live_serial;
            FM_FocalHost_redraw();
        }
    }
    /* A mod's native menu route (the welcome sheet's chips) opens stock's menu
     * with stock's recorded MENU command: no MENU key reached this page, so the
     * menu was left to stock. Take that menu over now, as for MENU, and follow
     * the route's moves; the route's own steps are stock commands, not keys. */
    if (xpp_focal_route_entry_due()) {
        xpp_focal_entry_begin(0, 0);
        xpp_focal_open_page();
    }
    if (!xpp_focal_open && xpp_focal_return_to_menu && menu_open &&
        ui_mode == XPP_UI_MODE_REC && !ui_mode_pending && !xpp_focal_pending &&
        (!xpp_focal_return_menu_osd || osd_current_screen == xpp_focal_return_menu_osd) &&
        FM_XppFocal_probe.registered && !FM_XppFocal_probe.error &&
        !FM_FocalHost_failed() && !FM_FEATURE_HIDDEN()) {
        if (FM_FocalHost_displayState() != FM_FOCAL_DISPLAY_CLOSED || !FM_FocalHost_displayReleased()) {
            xpp_focal_tap_arm(50u);
        } else {
            xpp_focal_return_to_menu = 0;
            FM_XppGL_stockHandoffReturned();
            xpp_focal_open_page();
        }
    }
    if (xpp_focal_return_to_menu && ui_mode != XPP_UI_MODE_REC && ui_mode != XPP_UI_MODE_SETUP_REC)
        xpp_focal_return_to_menu = 0;
    /* An import screen a route's last press asked for (Fn IMPORT RECIPE). */
    if (Focalized_xt20ReceiveBySoundPending)
        Focalized_xt20ReceiveBySoundPending(menu_open, xpp_focal_open &&
                                            !(xpp_menu_route_running && xpp_menu_route_running()));
    if (FM_FocalEditorLive_pending)
        FM_FocalEditorLive_pending(menu_open, xpp_focal_open && !(xpp_menu_route_running && xpp_menu_route_running()));
    /* The picker stock's Fn selector opened: once that selector is gone the
     * page goes too, without showing the I.Q. page over the shooting screen.
     * Stock's own OK leaves its selector before the choice applies. */
    if (xpp_focal_open && Focalized_xt20ImageQualityFn() && !xpp_focal_fn_closing && !menu_open)
        FM_XppFocal_closeFnPicker();
    if (xpp_focal_fn_closing && xpp_focal_open &&
        (!menu_open || FM_FocalHost_timestampMs() - xpp_focal_fn_closing_since > XPP_FOCAL_FN_CLOSING_MS)) {
        xpp_focal_fn_closing = 0;
        xpp_focal_close();
    }
    /* A route-owned row's choices screen is popped: the page shows stock's row
     * again once stock is back on its list. */
    if (xpp_focal_route_closing &&
        (!xpp_focal_open || !menu_open || !xpp_focal_hidden ||
         FM_FocalHost_timestampMs() - xpp_focal_route_closing_since > XPP_FOCAL_FN_CLOSING_MS))
        xpp_focal_route_closing = 0;
    if (xpp_focal_pending && !xpp_focal_open) {
        /* While the request waits, stock's screen may switch modes: SET-UP's
         * mode 5 for the Q editor a held Q opens. Keep waiting for Q there. */
        int waiting = ui_mode == XPP_UI_MODE_REC ||
            (ui_mode == XPP_UI_MODE_SETUP_REC && xpp_focal_pending_ms == XPP_FOCAL_PENDING_Q_MS);
        if (menu_open && ui_mode == XPP_UI_MODE_REC) {
            xpp_focal_pending = 0;
            xpp_focal_open_page();
        } else if (!waiting ||
                   FM_FocalHost_timestampMs() - xpp_focal_pending_since > xpp_focal_pending_ms) {
            xpp_focal_pending = 0; /* stock did not open its menu: neither does the page */
            if (!waiting) xpp_focal_pending_key = 0;
            xpp_focal_entry_end();
        } else if (xpp_focal_pending_ms != XPP_FOCAL_PENDING_Q_MS) {
            /* MENU's wait steps as stock's menu opens. A held Q's editor can
             * take seconds; poll it from the step's timer instead of spinning. */
            FM_FocalHost_schedule();
        }
    }
    /* Announce the editor while the press is still held in REC, once it is
     * longer than a tap (which opens Q, in REC). */
    if (!xpp_focal_pending || xpp_focal_pending_ms != XPP_FOCAL_PENDING_Q_MS)
        xpp_gl_page_due_record = 0;
    else if (!xpp_gl_page_due_record) {
        /* The record names the tick from which the page is due, and the stream
         * compares it on each live-view frame. On the camera nothing steps the
         * page during the hold (without a LUT the stream wakes nobody, and the
         * XPP platform has no delayed wake): an announcement made from this
         * step at 300 ms came only with stock's editor, too late for the
         * stream to give planes back, and the editor failed (error 4). */
        const unsigned int held = FM_FocalHost_timestampMs() - xpp_focal_pending_since;
        const unsigned int wait = held < XPP_FOCAL_Q_HELD_MS ?
            (XPP_FOCAL_Q_HELD_MS - held + XPP_FOCAL_TICK_MS - 1) / XPP_FOCAL_TICK_MS : 0;
        xpp_gl_page_due_record = (kernel_tick_count + wait) | 1u;
    }
    xpp_focal_entry_update();
    if (xpp_focal_open && menu_open && !xpp_focal_stock_seen) {
        xpp_focal_stock_seen = 1;
        xpp_focal_menu_osd_screen = osd_current_screen;
        ++FM_XppFocal_probe.stock_opened;
    }
    if (xpp_focal_open && Focalized_xt20ImageQualityPageIndex() != 0 &&
        (ui_mode != XPP_UI_MODE_REC || Focalized_xt20ImageQualityModeChanged()))
        xpp_focal_close();
    /* Stock left its menu (a mode change, a timeout): so does the page. */
    if (xpp_focal_open && xpp_focal_stock_seen && !menu_open) {
        unsigned int now = FM_FocalHost_timestampMs();
        /* Only the switch to SET-UP's mode keeps the menu: PLAY (4) leaves it.
         * A view-mode (panel) switch also reads closed while stock programs
         * the new panel: it keeps the menu, as the SET-UP switch does. */
        int switching = ui_mode_pending == XPP_UI_MODE_SETUP_REC ||
                        ui_mode == XPP_UI_MODE_SETUP_REC ||
                        FM_xpp_window_panel() != xpp_focal_panel ||
                        FM_xpp_window_settling();
        if (!xpp_focal_closing) {
            xpp_focal_closing = 1;
            xpp_focal_closing_since = now;
            xpp_focal_closing_switched = 0;
        }
        if (switching) xpp_focal_closing_switched = 1;
        /* BACK asked stock to close: no tab move is coming, so its menu byte
         * reading 0 is the close (the SET-UP mode switch back to REC included).
         * A BACK pressed while stock still switches onto SET-UP is not sent yet:
         * the byte is the switch's, and closing here left stock's menu on the
         * screen without the page (emulator, 2026-12-25).
         * A held Fn button's list (3) leads to no other screen of the menu. */
        const int tap_closed_menu = !xpp_focal_closing_switched &&
            ((xpp_focal_tap.kind == XPP_FOCAL_TAP_OPEN &&
              xpp_focal_tap.ok_sent && xpp_focal_tap.press_seen) ||
             (xpp_focal_tap_ok_ms && now - xpp_focal_tap_ok_ms < XPP_FOCAL_CLOSE_QUEUED_MS));
        if ((xpp_focal_close_queued && !xpp_focal_close_unsent && now - xpp_focal_close_queued_ms < XPP_FOCAL_SWITCHING_MS) ||
            tap_closed_menu || xpp_focal_qedit_mode == 3u ||
            (!xpp_focal_closing_switched && now - xpp_focal_closing_since >= XPP_FOCAL_CLOSED_MS) ||
            now - xpp_focal_closing_since >= XPP_FOCAL_SWITCHING_MS) {
            const int user_closing = xpp_focal_close_queued != 0;
            xpp_focal_closing = 0;
            ++FM_XppFocal_probe.stock_closed_first;
            xpp_focal_close();
            if (tap_closed_menu && !user_closing && menu_node.key != 0) {
                xpp_focal_return_to_menu = 1;
                xpp_focal_return_menu_osd = xpp_focal_menu_osd_screen;
            }
            xpp_focal_q_reopen_since = now ? now : 1u;
        } else if (!xpp_focal_closing_switched) {
            /* Stock is not switching modes and may draw nothing more: step on. */
            FM_FocalHost_schedule();
        } else {
            /* Mode switch back to REC (including closing MENU from SET UP):
             * poll via one-shot timer so xpp_focal_step closes after XPP_FOCAL_SWITCHING_MS
             * even if stock draws nothing more. */
            xpp_focal_tap_arm(200u);
        }
    } else {
        if (xpp_focal_closing) {
            unsigned int dip = FM_FocalHost_timestampMs() - xpp_focal_closing_since;
            if (dip > FM_XppFocal_probe.closed_dip_ms) FM_XppFocal_probe.closed_dip_ms = dip;
        }
        xpp_focal_closing = 0;
    }
    if (xpp_focal_open && xpp_focal_stock_seen && menu_open) xpp_focal_sync();
    /* A route-owned page's own OK opens stock's choices for its row with stock
     * commands, not keys. WHITE BALANCE and FILM SIMULATION are Focal's live
     * pickers for a key press: give the route the same screen once, and pop
     * stock's choices table again when the picker leaves. */
    if (xpp_focal_route_options_key &&
        (menu_node.table != xpp_focal_route_options_table || menu_node.key != xpp_focal_route_options_key))
        xpp_focal_route_options_key = 0;     /* stock left that screen */
    if (xpp_focal_open && xpp_focal_hidden && menu_open && ui_mode == XPP_UI_MODE_REC &&
        !xpp_focal_route_options_key && Focalized_xt20ImageQualityPageIndex() == 0 &&
        !FM_XppFocal_menuRailFocused() &&
        xpp_menu_route_owned && xpp_menu_route_owned()) {
        int setting = xpp_focal_edited_setting(
            xpp_focal_focused_image_property());
        if (xpp_focal_menu_live_picker_focused()) setting = -1;
        if (setting >= 0 && Focalized_xt20ImageQualityActivate((unsigned int)setting) > 0) {
            xpp_focal_route_options = 1;
            xpp_focal_route_options_table = menu_node.table;
            xpp_focal_route_options_key = menu_node.key;
            ++xpp_focal_live_serial;
            FM_FocalHost_redraw();
        }
    }
    xpp_focal_tap_step();
    xpp_focal_steer_step();
    xpp_focal_repeat_step();
    xpp_focal_arrival_update();
    /* A stock job can finish with the cursor still on the same row. */
    if (xpp_focal_open && xpp_focal_native_dialog()) xpp_focal_tap_arm(100u);
    /* Once frame 1 covers stock, re-sync so Q editor artwork draws without waiting for a key. */
    if (xpp_focal_open && !xpp_focal_hidden && xpp_focal_editor_needs_cover()) xpp_focal_tap_arm(50u);
    if (xpp_focal_watch) {
        int moved = menu_node.table != xpp_focal_watch_table || menu_node.key != xpp_focal_watch_key ||
                    menu_node.row != xpp_focal_watch_row;
        if (!xpp_focal_open || moved ||
            FM_FocalHost_timestampMs() - xpp_focal_watch_since > XPP_FOCAL_WATCH_MS)
            xpp_focal_watch = 0;
    }
    {
        /* The EVF lays the same design out at 720x540 (4:3); the LCD is
         * 720x480. The toolkit root and the renderer follow the panel. */
        const int evf = FM_xpp_window_panel() == FM_XPP_PANEL_EVF;
        FM_FocalHost_setScreenSize(evf ? XPP_GL_EVF_LOGICAL_WIDTH : XPP_GL_LCD_WIDTH,
            evf ? XPP_GL_EVF_LOGICAL_HEIGHT : XPP_GL_LCD_HEIGHT);
    }
    /* The banner follows the display state even while Focal's page is hidden
     * (stock shows its own toast then), so a change seen while hidden is not
     * replayed on the next show. */
    if (xpp_focal_open) FM_XppFocal_bannerStep();
    if (xpp_focal_open) {
        const unsigned int panel = FM_xpp_window_panel();
        if (panel != xpp_focal_panel) {
            xpp_focal_panel = panel;
            ++FM_XppFocal_probe.panel_toasts;
            /* The screen size follows the panel: lay the page out again at
             * 720x540 or 720x480 and draw it. Row pitch follows the height,
             * so the retained pixel scroll no longer puts the focused row
             * where it was: invalidate, so the rows settle and reveal the
             * focused row on the new panel, at the same page and cursor. */
            FM_XppMenu_changed();
            FM_FocalHost_redraw();
        }
        FM_XppFocal_probe.panel = xpp_focal_panel;
    }
    FM_XppFocal_probe.step_open = xpp_focal_open;
    FM_XppFocal_probe.active = xpp_focal_open;
    /* Keep a step due for held Q and for Fn's stock fallback if Focal
     * never gets its first frame. */
    if ((!xpp_focal_open && !FM_FocalHost_failed() && xpp_focal_pending) ||
        xpp_focal_entry_waits_fn())
        xpp_focal_tap_arm(100u);
    if (FM_XppFocal_sliderFinderStep(xpp_focal_open)) xpp_focal_tap_arm(250u);
    return xpp_focal_open ? FM_FOCAL_LAYOUT : FM_FOCAL_IDLE;
}
static enum FM_FocalStep xpp_focal_step(void)
{
    enum FM_FocalStep result; xt20_crumb(0u, 0u); result = xpp_focal_step__crumbed(); xt20_crumb(0u, 1u); return result;
}

static int xpp_focal_stop(void)
{
    xpp_focal_close();
    return 1;
}

/* A press from the shooting screen retries after a runtime failure (a layout
 * that did not fit, a display that failed to open); a failure during it leaves
 * that screen to stock again. Any press counts, not only MENU and Q: a function
 * button opens stock's FILM SIMULATION selector, and one failed page left that
 * selector to stock until MENU was pressed. Preparation errors stay. */
int FM_XppFocal_retry(unsigned int key, unsigned int phase)
{
    (void)key;
    return !FM_FEATURE_HIDDEN() && FM_XppFocal_probe.registered && ui_mode == XPP_UI_MODE_REC &&
        phase == X70_MENU_KEY_PRESS && x70_menu_rec_without_active_menu();
}

static void xpp_focal_failed(int error)
{
#if XPP_FOCAL_HAS_TEXT_FIELDS
    xpp_focal_close_text_entry();
#endif
    FM_XppFocal_probe.failure = (unsigned int)(error < 0 ? -error : error);
    xpp_focal_record_flight(XPP_FOCAL_FLIGHT_FAIL, FM_XppFocal_flightPage());
#ifdef XPP_FOCAL_Q_SESSION
    xpp_focal_q_failed();
#endif
    xpp_focal_close();
}

/* The visibility change can come from the settings task without a key or
 * another frame. Schedule the UI task to update the active page. */
static void xpp_focal_features_changed(void)
{
    FM_FocalHost_schedule();
}
FM_ON(FM_FeaturesChanged, xpp_focal_features_changed);

extern int FM_MenuAnimations_reduceMotion(void) __attribute__((weak));

static const struct FM_FocalRoot xpp_focal_root = {
    .key = xpp_focal_key,
    .key_result = xpp_focal_key_result,
    .step = xpp_focal_step,
    .component = xpp_focal_component,
    .stop = xpp_focal_stop,
    .failed = xpp_focal_failed,
    .reduce_motion = FM_MenuAnimations_reduceMotion,
};

const struct FM_FocalRoot *FM_XppFocal_root(void)
{
    return &xpp_focal_root;
}

/* Theme roles the X-T20 page draws with owned artwork: the row and back chevrons use
 * the provider's disclosure icon (without a resolved asset the chevron draws as a bare
 * square). */
static int xpp_focal_asset_resolve(enum Focal_AssetRole role, struct Focal_ResolvedAsset *out)
{
    unsigned int icon;
    if (!out) return 0;
    /* The value editor's wheel arrows are the back chevron turned a quarter
     * turn: the same owned path, no second artwork. */
    if (role == FOCAL_ASSET_SCROLL_UP || role == FOCAL_ASSET_SCROLL_DOWN) {
        *out = (struct Focal_ResolvedAsset){
            .id = X70_ICON_TURNED(X70_ICON_POINTER,
                role == FOCAL_ASSET_SCROLL_UP ? 1u : 3u),
            .kind = FOCAL_ASSET_KIND_VECTOR,
        };
        return 1;
    }
    if (xpp_focal_menu_asset(role, out)) return 1;
    if (role != FOCAL_ASSET_CHEVRON && role != FOCAL_ASSET_BACK) return 0;
    icon = FM_XppFocal_BodyOwnedRole(FM_XPP_ARTWORK_DISCLOSURE);
    if (!icon) return 0;
    *out = (struct Focal_ResolvedAsset){.id = icon, .kind = FOCAL_ASSET_KIND_VECTOR};
    return 1;
}

/* Stock captions for the X70 value editor's titles and section headings.
 * The X-T20 editor headings are its own literals; other resources resolve
 * through the stock catalog the menu model already reads. */
static char xpp_focal_caption_text[FOCAL_TEXT_BYTES];

static const char *xpp_focal_theme_caption(unsigned int resource)
{
    const char *text;
    if (!resource) return 0;
    text = FM_XppFocal_editorCaption(resource);
    if (!text) text = Focalized_xt20LiveCaption(resource);
    if (text) return text;
    if (!FM_XppFocal_valueText(resource, xpp_focal_caption_text, sizeof xpp_focal_caption_text))
        return 0;
    return xpp_focal_caption_text;
}

/* The keys a caption opens with, in the stock font's button glyphs: `label`
 * gets their caps' words, and the word after them is returned. */
static const char *xpp_focal_leading_keys(const char *caption, char *label, unsigned int capacity)
{
    static const struct { char glyph[4]; const char *cap; } keys[] = {
        {"\xef\x80\x80", FOCAL_KEY_BACK}, {"\xef\x80\x81", FOCAL_KEY_OK},
        {"\xef\x80\x84", FOCAL_KEY_DOWN}, {"\xef\x80\x87", FOCAL_KEY_UP},
        {"\xef\x80\x85", FOCAL_KEY_LEFT}, {"\xef\x80\x86", FOCAL_KEY_RIGHT},
        {"\xef\x80\x88", FOCAL_KEY_LEFT FOCAL_KEY_RIGHT}, {"\xef\x88\x80", FOCAL_KEY_Q},
    };
    unsigned int i = 0, used = 0;
    while (i < sizeof keys / sizeof *keys) {
        const unsigned int bytes = (unsigned int)strlen(keys[i].cap);
        if (strncmp(caption, keys[i].glyph, 3) || used + bytes >= capacity) {
            ++i;
            continue;
        }
        memcpy(label + used, keys[i].cap, bytes + 1u);
        used += bytes;
        caption += 3;
        i = 0;
    }
    while (used && *caption == ' ') ++caption;
    return caption;
}

/* Key hints: the caption as given and its key's cap. */
static int xpp_focal_key_caption(const struct Focal_FooterHint *hint, char *text,
                            unsigned int capacity, struct Focal_KeyCaption *out)
{
    unsigned int length, live = 0;
    const char *caption = hint ? hint->text : 0;
    *out = (struct Focal_KeyCaption){0};
    if (!hint || !capacity) return -1;
    /* The shared live picker's hints name a body text resource and draw their
     * key control with the word (the X70's inline key glyphs). */
    if (!caption && hint->text_resource) {
        const char *word = 0;
        if (Focalized_xt20LiveHint(hint->text_resource, &live, &word)) caption = word;
        else caption = xpp_focal_theme_caption(hint->text_resource);
    }
    if (!caption) return -1;
    caption = xpp_focal_leading_keys(caption, out->label, sizeof out->label);
    length = (unsigned int)strlen(caption);
    if (length >= capacity) length = capacity - 1u;
    memcpy(text, caption, length);
    text[length] = 0;
    out->caption = text;
    if (out->label[0]) return 0;
    /* The stock pickers' SET key is the LEFT control. */
    if (live == XPP_FOCAL_LIVE_KEY_LEFT || hint->glyph_role == FOCAL_FOOTER_GLYPH_LEFT) {
        strcpy(out->label, FOCAL_KEY_LEFT);
    } else if (live == XPP_FOCAL_LIVE_KEY_CONFIRM || hint->glyph_role == FOCAL_FOOTER_GLYPH_CONFIRM) {
        strcpy(out->label, FOCAL_KEY_OK);
    } else if (hint->glyph_role == FOCAL_FOOTER_GLYPH_CANCEL) {
        strcpy(out->label, FOCAL_KEY_BACK);
    } else if (hint->glyph_role == FOCAL_FOOTER_GLYPH_INLINE &&
               (hint->text_resource >> 24) == 0xfeu) {
        out->vector = hint->text_resource;
    }
    return 0;
}

static const struct Focal_ThemeAssets xpp_focal_theme_assets = {
    .resolve = xpp_focal_asset_resolve,
    .key_caption = xpp_focal_key_caption,
    .caption = xpp_focal_theme_caption,
};

void FM_XppFocal_prepare(void)
{
#if XPP_FOCAL_HAS_TEXT_FIELDS
    FM_TextEntry_setPresenter(xpp_focal_text_entry_presenting, FM_FocalHost_redraw);
#endif
    /* FocalUI's X100VI sizes, as on the X70's 720 by 480 screen. */
    Focalized_xt20ImageQualityPrepare();
    /* Stock's confirmation questions, read once while the text catalog is up. */
    xpp_focal_confirm_load();
    /* The stock menu tables are read at the first step (xpp_focal_menu_prepare). */
}

void FM_XppFocal_registration(int registered, unsigned int language_id)
{
    FM_XppFocal_probe.registered = registered != 0;
    FM_XppFocal_probe.language_id = language_id;
    if (!FM_XppFocal_probe.registered) FM_XppFocal_probe.error = 1;
}
