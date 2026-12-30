/* Focalized UI's root page on the X-T3: the stock REC menu as FocalUI draws it (tab rail, rows
 * with their values, group drill-down), opened over REC by MENU/OK and closed by BACK. MENU/OK
 * is consumed by the key filter, so the stock menu never opens under the page. FOCALIZED UI is not a
 * HIDE FEATURES row here: that page lives only in this menu, and the stock X-T3 menu has no row to
 * show it again.
 *
 * The root registers one runtime app directly (the X-T3 has no overlay host). It shows the page
 * from its frame step once the GL session is RUNNING, and while no page is open the step and the
 * key filter do nothing else. */
#include <string.h>
#include "fm_focal_host_renderer.h"
#include "fm_focal_host_touch.h"
#include "focal_ui.h"
#include "fm_gl_display.h"
#include "fm_graphics_pool.h"
#include "focal_gesture.h"
#include "focal_assets.h"
#include "focal_theme_assets.h"
#include "focal_footer.h"
#include "focal_components.h"
#include "appearance_style.h"
#include "assets.h"
#include "input_profile.h"
#include "x70_menu.h"
#include "x70_lifetime.h"
#include "focal_xpp_menu_model.h"
#include "focal_xt3_menu_model.h"
#include "x70_glyphs.h"
#include "x70_icons.h"
#include "xpp_settings.h"
#include "xpp_osd_publish.h"
#include "xt3_stock_menu_entry.h"
#include "xt3_tone_curve.h"
#include "xt3_stock_handoff.h"
#include "fm_features.h"
#include "fm_hook.h"
#include "fm_stock_messages.h"
#include "xt3_look.h"
#include "xt3_text_editor.h"
#include "xt3_menu_style.h"
#include "xt3_q_button.h"
#include "xt3_record_mode.h"
#include "touch_params.h"
#include "xt3_zone_frame.h"
#include "../recipe-qr-export/xpp/page.h"
#include "x70mod.h"
/* recipe-qr-export's page over the menu; absent without the mod. */
#pragma weak FM_RecipeQr_visible
#pragma weak FM_RecipeQr_screen
#pragma weak FM_RecipeQr_close

/* Stock's user-activity reset: the power-save and auto-dim timer, and the display idle timer. */
extern void ui_display_off_policy(void);
extern void ui_activity_reset(void);
extern void ui_idle_timer_rearm(void);
extern void Focalized_xt3MenuPublishOpenPage(unsigned int page);
/* FUJIMOD SET-UP's running BOOT SETUP change (xt3_fujimod_setup.c); absent where the STOCK look lists that row. */
extern void Focalized_xt3SetupMenuShown(int shown) __attribute__((weak));
extern void Focalized_xt3MenuCustomAbandon(void);
extern int Focalized_xt3MenuPrepare(void);
extern void Focalized_xt3MenuReset(void);
extern void Focalized_xt3MenuRefresh(void);
extern void Focalized_xt3MenuScreen(void);
extern int Focalized_xt3MenuFilmPicker(void);
extern void Focalized_xt3MenuMove(int direction);
extern void Focalized_xt3MenuPageStep(int direction);
extern int Focalized_xt3MenuFocusRail(int rail);
extern int Focalized_xt3MenuRightEnter(void);
extern int Focalized_xt3MenuActivate(void);
extern int Focalized_xt3MenuBack(void);
extern int Focalized_xt3MenuBusyStep(void);
extern int Focalized_xt3QuickPrepare(void (*between)(void));
extern void Focalized_xt3QuickHoldBase(void);
extern volatile unsigned char *Focal_xt3QuickCustomHeld(void);
extern int Focalized_xt3QuickIdle(void);
extern int Focalized_xt3QuickLive(void);
/* MENU STYLE X100VI: the shared menu stack over the stock menu tree (xt3_menu_tree.c). */
extern void Focalized_xt3TreeMenu(void (*closed)(void *), void *context);
extern void Focalized_xt3TreeOpenAtStyle(void);
extern void Focalized_xt3TreeClosed(void);
extern void Focalized_xt3TreeOpening(void);
extern int Focalized_xt3TreeWarmTab(unsigned int tab);
/* xt3_live_views.c: the tree's detail is a slider or a live picker, over the live image. */
extern int Focalized_xt3TreeLive(void);
extern int Focalized_xt3TreeAnswersOwed(void);
extern void Focalized_xt3TreeAnswersCheck(void);

/* What tests read. */
struct Focalized_Xt3RootProbe {
    unsigned int registered, opens, closes, active, error, key_events, last_key, last_phase;
    unsigned int steps, gl_state, show_tries, open_result, shown;
    /* The last runtime failure (error is cleared by the next MENU press) and how many there were. */
    unsigned int last_error, failures;
};
volatile struct Focalized_Xt3RootProbe Focalized_xt3RootProbe;

static struct Focal_Theme xt3_theme_storage X70_DATA_REGION_LATE(xt3_theme_storage);
void (*Focalized_themeAdjust)(struct Focal_Theme *theme, const struct Focal_Theme *base);
/* Pages read the theme through this; only Focalized_xt3ThemeApply and, in the X100VI look,
 * FUJIMOD SET-UP's appearance colors (appearance.c) write it. */
static const struct Focal_Theme *xt3_theme(void)
{
    if (Focalized_themeAdjust && Focalized_xt3StyleGet() == FOCALIZED_XT3_STYLE_X100VI)
        Focalized_themeAdjust(&xt3_theme_storage, &Focal_Theme_x100vi);
    return &xt3_theme_storage;
}
/* The page that is open: the menu, or Q. */
enum { XT3_PAGE_MENU = 1, XT3_PAGE_Q };
extern volatile unsigned char FM_FocalHostXp4_stockOwnsDisplay;
/* Openings in a row that never reached the screen, and when the open page was asked for. After
 * XT3_LOST_OPENINGS of them the next MENU or Q press is stock's, so that a page that cannot come up never
 * takes both menus away; the press after that tries the page again. */
enum { XT3_LOST_OPENINGS = 2, XT3_LOST_OPENING_MS = 4000 };
static unsigned int xt3_lost_openings, xt3_open_ms;
static unsigned int xt3_open, xt3_shown, xt3_serial, xt3_held_key;
/* The menu page draws the shared menu stack (MENU STYLE X100VI), as the style read when it
 * opened. */
static unsigned int xt3_tree;
/* The Q page's opening (xt3_q_page.c), and whether the Q key is down. */
static struct Focalized_Xt3QPageProps xt3_q_props;
static unsigned int xt3_q_down;

/* Hidden warm-up. After boot, once the camera has been idle in REC, Q, each further tab of the menu
 * and then its first tab are laid out and built once with the GL session hidden, so the glyphs, icons
 * and layout a first open or a first visit to a tab needs are already there (X-T4 2.12: a first visit
 * waited 7 to 30 ms for its glyphs; all tabs' glyphs fill 6 of the atlas's 8 pages). A tab warmed
 * before the warm-up was interrupted is not laid out again. It is separate from xt3_open: the key filter never sees it, the display
 * is never activated or made opaque, and a hidden frame publishes nothing. It runs from a one-shot timer
 * (no output pass reaches a hidden session) and the frame step. xt3_warm is the page being warmed. */
enum { XT3_WARM_IDLE, XT3_WARM_MENU, XT3_WARM_Q, XT3_WARM_DONE, XT3_WARM_ABORTED, XT3_WARM_GAVE_UP };
/* The body's thresholds for starting: its uptime and key idle time (FOCAL_XP4_WARM_*). On the
 * X-T3 it starts early: a Q opened right after power-on was built cold and took about 3 s (most of it the icons'
 * scratch in uncached memory, xt3_film_icons.c, since moved). */
#define XT3_WARM_MIN_UPTIME_MS FOCAL_XP4_WARM_MIN_UPTIME_MS
#define XT3_WARM_KEY_IDLE_MS FOCAL_XP4_WARM_KEY_IDLE_MS
/* A page is settled this long after its last hidden frame. A dozen pages are warmed one after another: at 200 ms each,
 * looked at every 100, a MENU press in the first seconds came before its page. */
#define XT3_WARM_QUIET_MS 100u
#define XT3_WARM_TICK_MS 50u
#define XT3_WARM_PAGE_TIMEOUT_MS 6000u
#define XT3_WARM_MAX_FAILURES 2u
#define XT3_WARM_RETRY_MS 1500u
#define XT3_WARM_STOCK_SETTLED_MS 200u /* how long stock's own start must have been over */
#define XT3_WARM_STOCK_TURN_MS 500u /* the longest one warm-up waits in all for the shooting task */
/* Which events are a person's: codes below FOCAL_XP4_KEY_STATES_FROM that are not in the body's range of switch
 * positions. The others (a dial's or the monitor's position, the lens's and the stabilizer's power) come by
 * themselves as the camera starts, and neither stop the warm-up nor put it off. A body without these facts counts
 * every event below 0x8000. */
#ifndef FOCAL_XP4_KEY_STATES_FROM
#define FOCAL_XP4_KEY_STATES_FROM 0x8000u
#endif
#ifdef FOCAL_XP4_KEY_SWITCH_FIRST
#define XT3_KEY_IS_SWITCH(key) ((key) >= FOCAL_XP4_KEY_SWITCH_FIRST && (key) <= FOCAL_XP4_KEY_SWITCH_LAST)
#else
#define XT3_KEY_IS_SWITCH(key) 0
#endif
/* A body that names the notices its start ends with (the stabilizer has power, then the camera is ready) is warmed
 * XT3_WARM_READY_MS after them, or at XT3_WARM_MIN_UPTIME_MS without them: a page built on the UI task while stock
 * starts holds up the shooting screen, which stock draws once more after the last of them. xt3_started counts them;
 * xt3_ready_ms is when the last came. */
#define XT3_WARM_READY_MS 1200u
static unsigned int xt3_started, xt3_ready_ms;
static void xt3_start_notice(unsigned int key)
{
#ifdef FOCAL_XP4_KEY_CAMERA_READY
    if (xt3_started == 0u && key == FOCAL_XP4_KEY_STABILIZER_ON) xt3_started = 1;
    else if (xt3_started == 1u && key == FOCAL_XP4_KEY_CAMERA_READY) {
        xt3_started = 2;
        xt3_ready_ms = FM_FocalHost_timestampMs();
    }
#else
    (void)key;
#endif
}
static int xt3_camera_started(unsigned int now)
{
    return (xt3_started == 2u && now - xt3_ready_ms >= XT3_WARM_READY_MS) || now >= XT3_WARM_MIN_UPTIME_MS;
}
/* What tests and the camera read: the state (XT3_WARM_*), when the warm-up started and ended
 * (native milliseconds, 0 before), how often it was aborted, the frames built hidden since it
 * started, and how long it waited for the shooting task. */
volatile struct {
    unsigned int state, start_ms, end_ms, aborts, hidden_frames, stock_turn_ms;
} Focalized_xt3WarmRecord;
extern volatile unsigned int xpp_gl_hidden_frames_record, xpp_gl_hidden_frame_ms_record;
/* The boot scan belongs to the memory-check mod; an image without it has nothing to wait for. */
extern volatile int MemoryCheck_bootScanned __attribute__((weak));
extern int FM_FocalHost_fontReady(void);
static unsigned int xt3_warm_failures;
static struct x70_timer xt3_warm_timer;
static unsigned int xt3_warm_tab, xt3_warm_tabs; /* the menu tab being warmed, and the tabs that were */
static unsigned char xt3_warm_lead; /* the first tab is warmed ahead of the others: MENU opens there */
extern volatile unsigned char input_record_mode;
static unsigned char xt3_warm_mode; /* the STILL/MOVIE switch as the page was started */
static unsigned int xt3_warm, xt3_last_key_ms, xt3_warm_page_ms, xt3_warm_page_frames, xt3_warm_frames_base;

static int xt3_asset_resolve(enum Focal_AssetRole role, struct Focal_ResolvedAsset *out)
{
    (void)role;
    (void)out;
    return 0;
}

static int xt3_qr_visible(void) { return FM_RecipeQr_visible && FM_RecipeQr_visible(); }
static void xt3_qr_close(void) { if (FM_RecipeQr_close) FM_RecipeQr_close(); }

/* The QR page's BACK hint: the BACK key and EXIT. No other page's hint
 * is captioned here. */
static int xt3_key_caption(const struct Focal_FooterHint *hint, char *text, unsigned int capacity,
                           struct Focal_KeyCaption *out)
{
    static const char back[] = "EXIT";
    if (!xt3_qr_visible() || hint->glyph_role != FOCAL_FOOTER_GLYPH_CANCEL || capacity < sizeof back) return -1;
    memcpy(text, back, sizeof back);
    *out = (struct Focal_KeyCaption){.caption = text, .label = FOCAL_KEY_BACK};
    return 0;
}

/* A stock message a component captions itself with (a wheel page's headings); it copies the text at once. */
static const char *xt3_caption(unsigned int resource)
{
    static char text[FOCAL_TEXT_BYTES];
    return resource && Focalized_xt3ResourceText(resource, text, sizeof text) ? text : 0;
}

static const struct Focal_ThemeAssets xt3_theme_assets = {
    .caption = xt3_caption,
    .resolve = xt3_asset_resolve,
    .key_caption = xt3_key_caption,
};

static unsigned int xt3_page(void) { return xt3_open ? xt3_open : xt3_warm; }

static void xt3_tree_closed(void *context);

/* What tests read: 1 while the page last laid out leaves the live image showing. */
static volatile unsigned int xt3_live_page;

static unsigned int xt3_live(void)
{
    if (xt3_page() == XT3_PAGE_Q) return Focalized_xt3QuickLive() && !Focalized_xt3QuickEditActive();
    return (xt3_tree ? Focalized_xt3TreeLive() : Focalized_xt3MenuFilmPicker()) != 0;
}

/* The menu stack lays out its own pages: when its top becomes or stops being a view over the live
 * image, the page lays out again with its new background. Checked when the stack asks for work and
 * after each frame, so it follows the frame that showed the new top. */
struct xt3_screen_state {
    unsigned char live, following;
};

static int xt3_screen_follow(void *state)
{
    struct xt3_screen_state *screen = state;
    if (xt3_live() != screen->live) Focal_relayout(screen);
    return 1;
}

static void xt3_screen(const void *unused)
{
    (void)unused;
    FOCAL_COMPONENT(Focalized_Xt3Screen) {
        struct xt3_screen_state *screen = FOCAL_STATE(struct xt3_screen_state);
        /* A picker over the live image leaves the page transparent: the camera shows the live
         * image where the layer has no alpha. */
        const unsigned int live = xt3_live();
        xt3_live_page = live;
        xpp_osd_publish_set_live_image(live);
        if (screen) {
            screen->live = (unsigned char)live;
            if (!screen->following) {
                screen->following = 1;
                Focal_work(screen, FM_FOCAL_CHANGE_APP | FM_FOCAL_CHANGE_FRAME, xt3_screen_follow);
            }
        }
        FOCAL_THEME(xt3_theme()) {
            FOCAL_LAYER(FOCAL_ID("focalized-xt3-page"),
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM},
                .backgroundColor = live ? (Clay_Color){0, 0, 0, 0} : xt3_theme()->background,
            ) {
                if (xt3_page() == XT3_PAGE_Q) Focalized_xt3QPage(&xt3_q_props);
                else if (xt3_qr_visible()) FM_RecipeQr_screen();
                else if (xt3_tree) Focalized_xt3TreeMenu(xt3_tree_closed, 0);
                else {
                    Focalized_xt3MenuScreen();
                    Focalized_xt3TextEditorScreen();
                }
            }
        }
    }
}

/* `page` opened, or 0: the open one closed. */
static void xt3_page_opened(unsigned int page)
{
    Focalized_xt3MenuPublishOpenPage(page);
    if (Focalized_xt3SetupMenuShown) Focalized_xt3SetupMenuShown(page == XT3_PAGE_MENU);
}

int Focalized_xt3RootMenuUp(void) { return xt3_open == XT3_PAGE_MENU; }
int Focalized_xt3RootTreeUp(void) { return xt3_open == XT3_PAGE_MENU && xt3_tree; }

/* UI task. A listed row's value changed outside the page's own keys (a recipe's SD card load ended): the page
 * draws from its copy of the rows, so they are read again and a frame is asked for. */
void Focalized_xt3RootValuesChanged(void)
{
    if (!Focalized_xt3RootMenuUp()) return;
    Focalized_xt3MenuRefresh();
    FM_FocalHost_redraw();
}

/* lib/menu and mods call this when the text of a listed row is not what the page read (a backup's percentage). The
 * step reads the rows again before it draws, once for several calls, at the same cursor and scroll position; what is
 * open over the list (a picker, an editor) stays. Without the menu there is nothing to drop: opening it reads them. */
static volatile unsigned int xt3_rows_stale;
void xpp_menu_labels_changed(void)
{
    if (!Focalized_xt3RootMenuUp()) return;
    xt3_rows_stale = 1;
    FM_FocalHost_redraw();
}

/* The screen draws from the menu's own state; the runtime wants a props pointer. */
static const unsigned char xt3_screen_props;

static void xt3_component(Focal_LayerComponent *component, const void **props,
                          unsigned int *opening)
{
    *component = xt3_page() ? xt3_screen : 0;
    *props = xt3_page() ? &xt3_screen_props : 0;
    if (opening) *opening = xt3_serial;
}

static void xt3_close(void);
static void xt3_warm_abort(int failure);

int Focalized_xt3RootQDown(void) { return xt3_q_down != 0; }

void Focalized_xt3RequestClose(void)
{
    if (!xt3_open) return;
    xt3_close();
    FM_FocalHost_inputSound();
}

void Focalized_xt3RootClose(void) { xt3_close(); }

static void xt3_close(void)
{
    if (!xt3_open) return;
    Focalized_xt3TextEditorClose();
    Focalized_xt3MenuCustomAbandon();
    Focalized_xt3QuickAssignClose();
    Focalized_xt3QuickEditThen(0);
    Focalized_xt3QuickEditClose();
    Focalized_xt3ToneCurveClose(1);
    Focalized_xt3ZoneRestore();
    xt3_qr_close();
    /* What the page leaves in use is kept: a mod's choice it applied (a film, from the menu or a Q
     * tile) is saved to the card. */
    Focalized_xppMenuKept();
    if (xt3_tree) Focalized_xt3TreeClosed();
    xt3_open = 0;
    FM_FocalHost_touchClose();
    Focalized_xppSetupReads = 0;
    xt3_page_opened(0);
    xt3_shown = 0;
    ++Focalized_xt3RootProbe.closes;
    Focalized_xt3RootProbe.active = 0;
    FM_FocalHost_release();
    FM_FocalHost_redraw();
}

/* Every change of the camera's mode goes through this routine of stock's, on the UI task: PLAY, SET UP, a computer
 * on the USB cable with USB CARD READER, the end of the power. The mode it goes to is in the byte at ui_mode + 3. The
 * menu and Q belong to shooting. Left open they stay on the screen over the new mode's own, since stock's drawing is
 * replaced while a page is shown, and stock sends no key there: with the cable in, an X-S10 showed a menu that
 * answered nothing where its USB screen belongs (emulator, 2026-12-27). They close here, before the mode changes, as a
 * half-press closes them, and a hand-over to stock's menu ends with them. SET UP is on a hand-over's way. */
enum { XT3_MODE_REC = 3, XT3_MODE_SET_UP = 5, XT3_MODE_NEXT = 3 /* &ui_mode + 3 */ };
/* The camera shoots and is not on its way to another mode: stock's routine clears the byte as it changes the mode. It
 * stays set for a while before the change when the camera switches itself off (an X-S10 cleans its sensor for up to
 * 20 s, emulator, 2026-12-27); stock takes no key then, and neither MENU/OK nor Q opens a page over it. */
static int xt3_stays_in_rec(void)
{
    const unsigned int next = (&ui_mode)[XT3_MODE_NEXT];
    return ui_mode == XT3_MODE_REC && (!next || next == XT3_MODE_REC);
}
extern void ui_commit_pending_frame_mode(void);
static void xt3_mode_change(void)
{
    const unsigned int next = (&ui_mode)[XT3_MODE_NEXT];
    if (next != XT3_MODE_REC) {
        xt3_close();
        if (next != XT3_MODE_SET_UP) Focalized_xt3StockHandoffStop();
    }
    FM_STOCK(ui_commit_pending_frame_mode)();
}
FM_HOOK_ENTRY(ui_commit_pending_frame_mode, xt3_mode_change);

/* A row stock runs itself (WIRELESS COMMUNICATION, FLASH FUNCTION SETTING, a live-data list):
 * the page closes and stock's own menu takes over at the row (xt3_stock_handoff.c). Runs on the UI
 * task, from the key filter. */
void Focalized_xt3StockHandoff(const struct Focalized_Xt3StockRoute *route)
{
    if (!xt3_open) return;
    /* Stock owns the display and memory while it runs the row: close GL fully, and keep the
     * runtime from reopening its hidden session until the next page opens. */
    FM_FocalHostXp4_stockOwnsDisplay = 1;
    xt3_close();
    FM_FocalHost_close();
    Focalized_xt3StockHandoffStart(route);
}

/* Set for an opening where the menu comes back as it was left, not at its first tab
 * (Focalized_xt3StockHandoffGaveUp). */
static unsigned char xt3_resume;
/* Runs on the stock UI task, which the stock menu readers expect. Opens nothing while the memory a page needs cannot
 * be had (the reservation of lib/memory/xp4/graphics refused, or full): the key that asked then goes on to stock's own menu. */
static void xt3_open_page(unsigned int page)
{
    const unsigned int tree = page == XT3_PAGE_MENU && Focalized_xt3StyleGet() == FOCALIZED_XT3_STYLE_X100VI;
    Focalized_xt3StockHandoffForget();
    if (!FM_graphics_pool_ready()) return;
    FM_FocalHostXp4_stockOwnsDisplay = 0; /* the runtime reopens its hidden session on its next step */
    (void)Focalized_xt3RecordModeSync();
    Focalized_xt3ThemeApply();
    if (page == XT3_PAGE_Q) {
        Focalized_xt3QuickHoldBase();
        if (!Focalized_xt3QuickPrepare(0)) return;
        if (Focalized_xt3StyleGet() == FOCALIZED_XT3_STYLE_X100VI && !Focalized_xt3QContentOpen()) return;
    } else if (!tree) {
        if (!Focalized_xt3MenuPrepare()) return;
        xt3_rows_stale = 0;
        if (xt3_resume) Focalized_xt3MenuRefresh();
        else Focalized_xt3MenuReset();
    }
    if (tree) Focalized_xt3TreeOpening();
    xt3_tree = tree;
    xt3_q_props = (struct Focalized_Xt3QPageProps){xt3_serial + 1u, 0, 0};
    xt3_open = page;
    Focalized_xppMenuKept(); /* what the camera holds before the page applies anything */
    xt3_open_ms = FM_FocalHost_timestampMs();
    FM_FocalHost_touchOpen();
    xt3_page_opened(page);
    Focalized_xt3ZoneHide();
    if (page == XT3_PAGE_MENU) Focalized_xt3StockMenuEntry();
    xpp_osd_publish_set_opaque_frames(1);
    xt3_shown = 0;
    ++xt3_serial;
    ++Focalized_xt3RootProbe.opens;
    Focalized_xt3RootProbe.active = 1;
    FM_FocalHost_redraw();
    FM_FocalHost_schedule();
}

/* The tree menu opens at a place of its own (xt3_menu_tree.c): the row a stock screen was opened from, or a function
 * button's setting. 1 when it is up; the conditions are a MENU press's. On the UI task. */
int Focalized_xt3RootOpenMenu(void)
{
    if (xt3_open || FM_FEATURE_HIDDEN() || !Focalized_xt3RootProbe.registered || Focalized_xt3RootProbe.error ||
        !xt3_stays_in_rec() || !xpp_osd_publish_display_memory_free() || !x70_menu_rec_without_active_menu() ||
        Focalized_xt3StyleGet() != FOCALIZED_XT3_STYLE_X100VI)
        return 0;
    if (xt3_warm) xt3_warm_abort(0);
    xt3_open_page(XT3_PAGE_MENU);
    return xt3_open != 0;
}

/* BACK at the tree's first page: the menu closes, as BACK on the other styles' rows does. */
static void xt3_tree_closed(void *context)
{
    (void)context;
    xt3_close();
    Focalized_xt3StockMenuEntry();
}

/* MENU STYLE changed while the menu is open: the page opens again in the chosen style, at its
 * MENU STYLE row. */
static void xt3_restyle(void)
{
    const unsigned int tree = Focalized_xt3StyleGet() == FOCALIZED_XT3_STYLE_X100VI;
    if (xt3_open != XT3_PAGE_MENU || tree == xt3_tree) return;
    xt3_close();
    if (tree) Focalized_xt3TreeOpenAtStyle();
    xt3_open_page(XT3_PAGE_MENU);
}

/* The assignment page opened from the tree is left: the menu comes back at its row. */
static void (*xt3_edit_returns)(void);
static void xt3_edit_left(void)
{
    void (*returns)(void) = xt3_edit_returns;
    if (xt3_open != XT3_PAGE_Q || Focalized_xt3QuickEditActive() || !returns) return;
    xt3_close();
    returns();
}

/* EDIT/SAVE QUICK MENU from the tree: Q opens on its assignment page, and stays unless `returns` opens the menu
 * again. */
void Focalized_xt3RootOpenQuickEdit(void (*returns)(void))
{
    if (xt3_open != XT3_PAGE_MENU) return;
    xt3_close();
    xt3_open_page(XT3_PAGE_Q);
    if (xt3_open != XT3_PAGE_Q) return;
    if (!Focalized_xt3QuickEditOpen(Focalized_xt3QuickFocus())) return;
    xt3_edit_returns = returns;
    if (returns) Focalized_xt3QuickEditThen(xt3_edit_left);
    FM_FocalHost_redraw();
}

/* The runtime opens its GL session hidden once the stock font is ready; the page is shown only
 * from the step, after that session is RUNNING. */
static enum FM_FocalStep xt3_show_step(void)
{
    struct FM_GLDisplay *display = FM_FocalRenderer_glDisplay();
    int result;
    Focalized_xt3RootProbe.gl_state = (unsigned int)FM_GLDisplay_state(display);
    if (FM_GLDisplay_state(display) != FM_GL_RUNNING) {
        FM_FocalHost_wait(1);
        FM_FocalHost_schedule();
        return FM_FOCAL_IDLE;
    }
    if (xt3_shown) return FM_FOCAL_LAYOUT;
    ++Focalized_xt3RootProbe.show_tries;
    result = FM_FocalHost_show();
    Focalized_xt3RootProbe.open_result = (unsigned int)result;
    if (result < 0) {
        Focalized_xt3RootProbe.error = (unsigned int)-result;
        FM_FocalHost_fail(result);
        return FM_FOCAL_IDLE;
    }
    xt3_shown = 1;
    xt3_lost_openings = 0;
    Focalized_xt3RootProbe.shown = 1;
    return FM_FOCAL_LAYOUT;
}

/* Between the pieces of the warm-up's work, on the UI task: sleep one tick, which gives stock's
 * shooting task the core, and more while that task is behind with its messages. Never for a page a key
 * opened, and only on a body whose shooting task is known to lose messages. */
static void xt3_warm_stock_turn(void)
{
    unsigned int start;
    const unsigned int before = Focalized_xt3WarmRecord.stock_turn_ms;
    if (!xt3_warm || xt3_open || !FM_StockMessages_requestsWait()) return;
    FM_FocalHost_wait(1);
    start = FM_FocalHost_timestampMs();
    while (Focalized_xt3WarmRecord.stock_turn_ms < XT3_WARM_STOCK_TURN_MS && !FM_StockMessages_receiverKeepsUp()) {
        FM_FocalHost_wait(1);
        Focalized_xt3WarmRecord.stock_turn_ms = before + (FM_FocalHost_timestampMs() - start);
    }
}

/* The warm-up's frame step: the page lays out hidden; nothing is shown. */
static enum FM_FocalStep xt3_warm_step(void)
{
    xt3_warm_stock_turn();
    if (FM_GLDisplay_state(FM_FocalRenderer_glDisplay()) != FM_GL_RUNNING) return FM_FOCAL_IDLE;
    return FM_FOCAL_LAYOUT;
}

/* A change of FUJIMOD SET-UP's message (BOOT SETUP): the installer's completion callback runs on the
 * timer task, and on the camera (2026-12-13) the message stayed up after the install until a key
 * press. While the installer works the page checks again every 250 ms, so the message goes without
 * that callback. */
static struct x70_timer xt3_busy_timer;
static void xt3_busy_poll(void) { FM_FocalHost_schedule(); }
static void xt3_busy_timer_due(void) { (void)x70_menu_post(xt3_busy_poll); }

static enum FM_FocalStep xt3_step(void)
{
    ++Focalized_xt3RootProbe.steps;
    if (!xt3_open) return xt3_warm ? xt3_warm_step() : FM_FOCAL_IDLE;
    if (xt3_open == XT3_PAGE_MENU && xt3_tree && Focalized_xt3RecordModeSync())
        FM_FocalHost_redraw();
    Focalized_xt3ZoneHide();
    /* The rows drawn at once, then idle until the installer's completion callback redraws. */
    if (xt3_open == XT3_PAGE_MENU && xt3_shown && !xt3_tree) {
        switch (Focalized_xt3MenuBusyStep()) {
        case 1: /* needs its first frame: a layout without a change draws nothing */
            FM_FocalHost_redraw();
            return FM_FOCAL_LAYOUT;
        case 2: /* the installer works */
            (void)x70_timer_start(&xt3_busy_timer, X70_TIMER_ONESHOT, 250u, xt3_busy_timer_due);
            return FM_FOCAL_IDLE;
        case 3: /* done: draw the rows again */
            FM_FocalHost_redraw();
            return FM_FOCAL_LAYOUT;
        }
    }
    if (xt3_open == XT3_PAGE_MENU && xt3_rows_stale) {
        xt3_rows_stale = 0;
        Focalized_xt3MenuRefresh();
    }
    /* The page that opened is on the screen: now stock is asked about the rows it took from the last opening. */
    if (xt3_open == XT3_PAGE_MENU && xt3_tree && xt3_shown && Focalized_xt3TreeAnswersOwed() &&
        FM_FocalHost_layoutCurrent() && FM_FocalHost_presentedSince(FM_FocalHost_laidOutMark()))
        Focalized_xt3TreeAnswersCheck();
    return xt3_show_step();
}

static void xt3_changed(void)
{
    FM_FocalHost_redraw();
    FM_FocalHost_inputSound();
}

/* The key filter consumes the key, so stock's key handlers (which reset the idle timers) never see
 * it: the page makes the same three calls as stock's key gate, in its order, once per press or
 * repeat it consumes. */
static void xt3_user_activity(unsigned int phase)
{
    if (phase != X70_MENU_KEY_PRESS && phase != X70_MENU_KEY_REPEAT) return;
    ui_display_off_policy();
    ui_activity_reset();
    ui_idle_timer_rearm();
}

/* Front command dial turns (CMD2_L, CMD2_R in fujimod/catalog/firmware/xt3/5.11/control-ids.generated.json).
 * The body's bindings map them (input_bindings_xp4_dials.c): in the X100VI menu a turn steps a page
 * of rows; everywhere else each turn is one step, so they adjust as the rear dial does. The tone
 * curve alone takes them here, to pick its point. A body without a front-dial turn among its located
 * contacts (the X-E4 2.01) names a key no press carries (FOCAL_XP4_KEY_FRONT_DIAL_*), so there no key
 * picks a point. */
#define XT3_KEY_FRONT_DIAL_TURN_LEFT FOCAL_XP4_KEY_FRONT_DIAL_LEFT
#define XT3_KEY_FRONT_DIAL_TURN_RIGHT FOCAL_XP4_KEY_FRONT_DIAL_RIGHT

/* The tree's keys go to the toolkit: the focused component first, then its ancestors, last the
 * menu stack, which takes every menu key. The shutter and PLAYBACK close the page and stay
 * stock's; Q is taken (stock's Q would open under the page). */
static int xt3_key_tree(struct Focal_Event *event, unsigned int phase, int taken)
{
    if (!event) return taken;
    xt3_user_activity(phase);
    if (event->kind == FOCAL_KEY) {
        if (event->key == FOCALIZED_KEY_CAPTURE || event->key == FOCALIZED_KEY_PLAYBACK) {
            xt3_close();
            return 0;
        }
        if (event->key == FOCALIZED_KEY_QUICK_MENU || event->key == FOCALIZED_KEY_QUICK_MENU_RELEASE) return 1;
    }
    event->time_ms = FM_FocalHost_timestampMs();
    (void)Focalized_xt3RecordModeSync();
    if (FM_FocalHost_dispatch(event) && event->kind != FOCAL_KEY) FM_FocalHost_inputSound();
    xt3_restyle();
    return 1;
}

/* Q's keys go to the Q page, which owns the root responder (xt3_q_page.c). */
static int xt3_key_q(struct Focal_Event *event, unsigned int phase)
{
    (void)phase;
    event->time_ms = FM_FocalHost_timestampMs();
    (void)FM_FocalHost_dispatch(event);
    return 1;
}

static int xt3_key_page(unsigned int key, unsigned int phase, int taken)
{
    struct Focal_Event event;
    int mapped = Focalized_inputEvent(key, phase, &event);
    ++Focalized_xt3RootProbe.key_events;
    Focalized_xt3RootProbe.last_key = key;
    Focalized_xt3RootProbe.last_phase = phase;

    if (mapped && event.kind == FOCAL_KEY && event.key == FOCALIZED_KEY_QUICK_MENU && phase == X70_MENU_KEY_PRESS)
        xt3_q_down = 1;
    if (mapped && event.kind == FOCAL_KEY && event.key == FOCALIZED_KEY_QUICK_MENU_RELEASE) xt3_q_down = 0;
    /* Q's release goes to the Q page, as its press did. Before the held-key check, which takes every
     * release of a press the page took. */
    if (xt3_open == XT3_PAGE_Q && mapped && event.kind == FOCAL_KEY &&
        event.key == FOCALIZED_KEY_QUICK_MENU_RELEASE) {
        if (xt3_held_key == key) xt3_held_key = 0;
        return xt3_key_q(&event, phase);
    }
    if (phase == X70_MENU_KEY_RELEASE && xt3_held_key == key) {
        xt3_held_key = 0;
        return 1;
    }

    /* Stock took the display memory while the page was open (the X-T4's panorama): the page closes
     * and the key goes on to stock. */
    if (xt3_open && !xpp_osd_publish_display_memory_free()) xt3_close();

    /* The page was asked for long ago and is not on the screen: it is given up, and this press starts
     * over. */
    if (xt3_open && !xt3_shown && phase == X70_MENU_KEY_PRESS && key < 0x8000u &&
        FM_FocalHost_timestampMs() - xt3_open_ms >= XT3_LOST_OPENING_MS) {
        xt3_close();
        ++xt3_lost_openings;
    }

    if (xt3_open && phase != X70_MENU_KEY_RELEASE && Focalized_xt3StockPageUnseen() && Focalized_inputOnlyMoves(key, phase))
        return 1;
    if (!xt3_open) {
        int quick;
        if (FOCALIZED_XT3_WAY_BACK && !FM_FEATURE_HIDDEN() && Focalized_xt3RootProbe.registered &&
            Focalized_xt3StockWayBackKey(key, phase, Focalized_inputOnlyMoves(key, phase)))
            return 1;
        /* The hand-off's own keys go to stock's menu. */
        if (phase == X70_MENU_KEY_PRESS && Focalized_xt3StockHandoffPress(key)) return taken;
        /* A Q BUTTON another mod bound to an action is that mod's (x70_menu_key_reassigned). */
        quick = mapped && phase == X70_MENU_KEY_PRESS && event.kind == FOCAL_KEY &&
            event.key == FOCALIZED_KEY_QUICK_MENU &&
            !(x70_menu_key_reassigned && x70_menu_key_reassigned(key));
        /* Q with another function is stock's, from this press to its release. */
        if (quick && !Focalized_xt3QKeyIsQuickMenu()) return taken;
        /* A runtime failure no longer disables the page for good: this MENU or Q press retries it (Q alone fell to stock until MENU). */
        if (Focalized_xt3RootProbe.registered && Focalized_xt3RootProbe.error && FM_FocalHost_failed() &&
            phase == X70_MENU_KEY_PRESS && (quick || Focalized_inputEntersMenu(key, phase, FOCALIZED_INPUT_SHOOTING))) {
            FM_FocalHost_clearFailure();
            Focalized_xt3RootProbe.error = 0;
        }
        if (FM_FEATURE_HIDDEN() || !Focalized_xt3RootProbe.registered || Focalized_xt3RootProbe.error ||
            !xt3_stays_in_rec() || !xpp_osd_publish_display_memory_free() ||
            !(quick || Focalized_inputEntersMenu(key, phase, FOCALIZED_INPUT_SHOOTING)) || taken ||
            !x70_menu_rec_without_active_menu() || Focalized_xt3StockNeedsOk())
            return taken;
        if (xt3_lost_openings >= XT3_LOST_OPENINGS) {
            xt3_lost_openings = 0;
            return taken;
        }
        xt3_open_page(quick ? XT3_PAGE_Q : XT3_PAGE_MENU);
        if (xt3_open) xt3_user_activity(phase);
        /* The opening press holds on into EDIT/SAVE QUICK MENU, timed from now. */
        if (xt3_open == XT3_PAGE_Q) {
            xt3_q_props.opened_ms = FM_FocalHost_timestampMs();
            xt3_q_props.pressed = 1;
        }
        return xt3_open ? 1 : taken;
    }

    if (phase != X70_MENU_KEY_PRESS && phase != X70_MENU_KEY_REPEAT) return taken;
    /* A diagonal of the focus stick does nothing on any page, as in stock's own menu. Left to stock it reached the
     * shooting screen under the page, which opened FOCUS AREA for it and moved the focus frame. Its release is taken
     * with its press; the release of one stock had before the page opened stays stock's. */
    if (Focalized_inputStickDiagonal(key)) {
        xt3_user_activity(phase);
        return 1;
    }
    if (xt3_open == XT3_PAGE_MENU && xt3_tree) return xt3_key_tree(mapped ? &event : 0, phase, taken);
    /* Outside the X100VI menu a front-dial turn is one step, as the rear dial's. */
    if (mapped && event.kind == FOCAL_ADJUST && event.dial == FOCAL_DIAL_FRONT) event.amount = event.amount < 0 ? -1 : 1;
    if (xt3_open == XT3_PAGE_Q) {
        if (!mapped) return taken;
        xt3_user_activity(phase);
        if (event.kind == FOCAL_KEY) {
            if (event.key == FOCALIZED_KEY_CAPTURE || event.key == FOCALIZED_KEY_PLAYBACK) {
                xt3_close();
                return 0;
            }
            /* MY MENU's pin and delete buttons are the menu's: on Q they stay stock's. */
            if (event.key == FOCALIZED_KEY_AE_LOCK || event.key == FOCALIZED_KEY_AF_LOCK ||
                event.key == FOCALIZED_KEY_DELETE)
                return taken;
        }
        return xt3_key_q(&event, phase);
    }
    if (xt3_open == XT3_PAGE_MENU && Focalized_xt3ToneCurveActive() &&
        (key == XT3_KEY_FRONT_DIAL_TURN_LEFT || key == XT3_KEY_FRONT_DIAL_TURN_RIGHT)) {
        xt3_user_activity(phase);
        Focalized_xt3ToneCurveStepItem(0u, key == XT3_KEY_FRONT_DIAL_TURN_LEFT ? -1 : 1);
        xt3_changed();
        return 1;
    }
    if (!mapped) return taken;
    xt3_user_activity(phase);

    if (xt3_qr_visible() && event.kind != FOCAL_KEY) {
        if (event.kind == FOCAL_BACK || (event.kind == FOCAL_MOVE && event.direction == FOCAL_LEFT)) {
            xt3_qr_close();
            xt3_changed();
        }
        return 1;
    }
    if (Focalized_xt3TextEditorEvent(&event)) {
        xt3_changed();
        return 1;
    }
    if (Focalized_xt3ToneCurveEvent(&event)) {
        if (!Focalized_xt3ToneCurveActive()) Focalized_xt3MenuRefresh(); /* closed: the row shows what it holds */
        xt3_changed();
        return 1;
    }
    switch (event.kind) {
    case FOCAL_KEY:
        if (event.key == FOCALIZED_KEY_CAPTURE || event.key == FOCALIZED_KEY_PLAYBACK) {
            xt3_close();
            return 0;
        }
        return event.key == FOCALIZED_KEY_QUICK_MENU ||
            event.key == FOCALIZED_KEY_QUICK_MENU_RELEASE ? 1 : taken;
    case FOCAL_BACK:
        if (Focalized_xt3MenuBack()) xt3_changed();
        else {
            xt3_close();
            Focalized_xt3StockMenuEntry();
        }
        return 1;
    case FOCAL_MOVE:
        if (event.direction == FOCAL_LEFT || event.direction == FOCAL_RIGHT) {
            if (Focalized_xt3MenuFocusRail(event.direction == FOCAL_LEFT)) xt3_changed();
            else if (event.direction == FOCAL_RIGHT && phase == X70_MENU_KEY_PRESS &&
                     Focalized_xt3MenuRightEnter()) xt3_changed();
        } else if (event.direction == FOCAL_UP || event.direction == FOCAL_DOWN) {
            Focalized_xt3MenuMove(event.direction == FOCAL_UP ? -1 : 1);
            xt3_changed();
        }
        return 1;
    case FOCAL_ACTIVATE:
        if (Focalized_xt3MenuActivate()) xt3_changed();
        xt3_restyle(); /* MENU STYLE > X100VI */
        return 1;
    case FOCAL_ADJUST: /* the rear dial moves rows and steps values as UP and DOWN do */
        Focalized_xt3MenuMove(event.amount < 0 ? -1 : 1);
        xt3_changed();
        return 1;
    default:
        return taken;
    }
}

/* A press that closes the page releases the runtime, whose key result then never arrives; the hold
 * is recorded here so the release is consumed too. Stock's Q release handler otherwise reverts the
 * value the dial changed. */
static void xt3_warm_abort(int failure);
static void xt3_play_release(void);
/* 1: PLAY pressed, GL closed; 2: stock reached playback (or never did, XT3_PLAY_ENTRY_MS). */
static unsigned char xt3_play_closed;
static unsigned int xt3_play_ms;
#define XT3_PLAY_ENTRY_MS 5000u
#define XT3_KEY_PLAY 10u /* PLAY (input_bindings_xp4_dials.c, input_bindings_xe4_201.c) */

static int xt3_key(unsigned int key, unsigned int phase, int taken)
{
    int consumed;
    xt3_start_notice(key);
    if (key < FOCAL_XP4_KEY_STATES_FROM && !XT3_KEY_IS_SWITCH(key)) {
        xt3_last_key_ms = FM_FocalHost_timestampMs();
        if (xt3_warm) xt3_warm_abort(0);
        if (key == XT3_KEY_PLAY && phase == X70_MENU_KEY_PRESS) xt3_play_release();
    }
    consumed = xt3_key_page(key, phase, taken);
    if (phase == X70_MENU_KEY_PRESS && consumed && !xt3_open) xt3_held_key = key;
    return consumed;
}

/* A hand-off that gave up short of its row (xt3_stock_handoff.c: stock did not take the typed keys in
 * time). UI task. What the user gets depends on where stock is, and no key is typed to move it,
 * since stock is not taking them:
 * - on its shooting screen (its menu never opened, or closed again): the page comes back as the
 *   hand-off left it, on the row, so it is plain that the row did not open and it can be pressed again.
 *   It opens as for a MENU/OK press there, under the same conditions;
 * - with its own menu up part of the way: that menu stays, where the camera's own keys work (0: the
 *   hand-off then has stock draw it again without the loading spinner). */
#define XT3_KEY_MENU_OK 1u /* MENU/OK (input_profile_xt3_511.c) */
int Focalized_xt3StockHandoffGaveUp(void)
{
    int opened;
    if (xt3_open) return 1; /* by a MENU/OK or Q of the camera's: the key below would be the page's */
    xt3_resume = 1;
    opened = xt3_key(XT3_KEY_MENU_OK, X70_MENU_KEY_PRESS, 0);
    xt3_resume = 0;
    return opened;
}

#if FOCALIZED_XT3_WAY_BACK
/* The end of a way back that began on the shooting screen (FOCUS AREA from the focus stick): the menu opens at its first
 * tab, under the conditions of a MENU/OK press. UI task. */
int Focalized_xt3StockHandoffOpenMenu(void)
{
    return xt3_open || xt3_key(XT3_KEY_MENU_OK, X70_MENU_KEY_PRESS, 0);
}
#endif

static void xt3_key_result(unsigned int key, unsigned int phase, int consumed)
{
    if (phase == X70_MENU_KEY_RELEASE) Focalized_xt3StockHandoffReleased(key);
    if (phase == X70_MENU_KEY_PRESS && consumed) xt3_held_key = key;
    if (phase == X70_MENU_KEY_RELEASE && xt3_held_key == key) xt3_held_key = 0;
}

static int xt3_stop(void) { return 1; }

/* The runtime failed (it closes its display itself). The page is dropped so the next MENU press
 * opens a fresh one: error blocks the open until that press clears it. */
static void xt3_failed(int error)
{
    Focalized_xt3RootProbe.error = (unsigned int)(error < 0 ? -error : error);
    Focalized_xt3RootProbe.last_error = Focalized_xt3RootProbe.error;
    ++Focalized_xt3RootProbe.failures;
    Focalized_xt3RootProbe.active = 0;
    if (xt3_warm) {
        xt3_warm = 0;
        (void)Focalized_xt3TreeWarmTab(0);
        Focalized_xt3WarmRecord.state = XT3_WARM_GAVE_UP;
    }
    if (!xt3_open) return;
    if (!xt3_shown) ++xt3_lost_openings;
    Focalized_xt3TextEditorClose();
    Focalized_xt3MenuCustomAbandon();
    xt3_qr_close();
    if (xt3_tree) Focalized_xt3TreeClosed();
    xt3_open = 0;
    xt3_shown = 0;
    FM_FocalHost_touchClose();
    Focalized_xppSetupReads = 0;
    xt3_page_opened(0);
}

/* Motion follows MENU ANIMATIONS, as on the X-T20 (on without the mod). The animation clock
 * ticks on the stock output pass a published frame asks for; a frame step that publishes nothing
 * gets its tick from the platform's refresh pacer (lib/focal-host/xp4). */
extern int FM_MenuAnimations_reduceMotion(void) __attribute__((weak));
/* 1: without the mod, the body's lists and pages land at once instead of gliding, and MENU ANIMATIONS starts OFF. */
#ifndef FOCAL_XT3_REDUCED_MOTION
#define FOCAL_XT3_REDUCED_MOTION 0
#endif
static int xt3_reduce_motion(void)
{
    return FM_MenuAnimations_reduceMotion ? FM_MenuAnimations_reduceMotion() : FOCAL_XT3_REDUCED_MOTION;
}

static const struct FM_FocalRoot xt3_root = {
    .reduce_motion = xt3_reduce_motion,
    .key = xt3_key,
    .key_result = xt3_key_result,
    .step = xt3_step,
    .component = xt3_component,
    .stop = xt3_stop,
    .failed = xt3_failed,
};

/* The X-Processor 4 Focalized UI root, for mods whose settings act only on it (MENU ANIMATIONS
 * shows its row where this or the X-T20 root FM_XppFocal_root is linked). */
const struct FM_FocalRoot *Focalized_root(void) { return &xt3_root; }

static void xt3_warm_finish(unsigned int state)
{
    xt3_warm = 0;
    xt3_warm_tab = 0;
    xt3_warm_lead = 0;
    (void)Focalized_xt3TreeWarmTab(0);
    Focalized_xt3WarmRecord.state = state;
    Focalized_xt3WarmRecord.end_ms = FM_FocalHost_timestampMs();
    Focalized_xt3WarmRecord.hidden_frames = xpp_gl_hidden_frames_record - xt3_warm_frames_base;
    FM_FocalHost_redraw();
    FM_FocalHost_schedule();
}

/* A key, a mode change or a stock menu: stop, and try again after the retry spacing once the
 * camera is idle again. Only a failure counts toward giving up. */
static void xt3_warm_abort(int failure)
{
    ++Focalized_xt3WarmRecord.aborts;
    if (failure) ++xt3_warm_failures;
    xt3_warm_finish(xt3_warm_failures >= XT3_WARM_MAX_FAILURES ? XT3_WARM_GAVE_UP : XT3_WARM_ABORTED);
}

static int xt3_warm_start_page(unsigned int page, unsigned int state)
{
    const unsigned int tree = page == XT3_PAGE_MENU && Focalized_xt3StyleGet() == FOCALIZED_XT3_STYLE_X100VI;
    /* The same stock reads a press makes, on the UI task; the open resets and reads them again. */
    Focalized_xt3ThemeApply();
    if (page == XT3_PAGE_Q) {
        xt3_warm = page; /* for the turns of the shooting task between the tiles */
        /* Where the position in use has its own selection, its tiles are read as the open reads them: on BASE. */
        if (Focal_xt3QuickCustomHeld()) Focalized_xt3QuickHoldBase();
        if (!Focalized_xt3QuickPrepare(xt3_warm_stock_turn)) return 0;
        if (Focalized_xt3StyleGet() == FOCALIZED_XT3_STYLE_X100VI && !Focalized_xt3QContentOpen()) return 0;
    } else if (!tree) {
        if (!Focalized_xt3MenuPrepare()) return 0;
        Focalized_xt3MenuReset();
    }
    xt3_tree = tree;
    xt3_q_props = (struct Focalized_Xt3QPageProps){xt3_serial + 1u, 0, 0};
    xt3_warm = page;
    xt3_warm_mode = input_record_mode;
    Focalized_xt3WarmRecord.state = state;
    xt3_warm_page_ms = FM_FocalHost_timestampMs();
    xt3_warm_page_frames = xpp_gl_hidden_frames_record;
    ++xt3_serial;
    FM_FocalHost_redraw();
    FM_FocalHost_schedule();
    return 1;
}

/* The menu's next page to warm: the first tab, then each further one, and last the first again, which
 * stays laid out for the opening. */
static int xt3_warm_next_tab(void)
{
    const unsigned int tree = Focalized_xt3StyleGet() == FOCALIZED_XT3_STYLE_X100VI;
    if (tree && Focalized_xt3WarmRecord.state == XT3_WARM_Q) {
        xt3_warm_lead = 1;
        (void)Focalized_xt3TreeWarmTab(0);
        return xt3_warm_start_page(XT3_PAGE_MENU, XT3_WARM_MENU);
    }
    xt3_warm_lead = 0;
    if (xt3_warm_tab) xt3_warm_tabs |= 1u << xt3_warm_tab;
    while (tree && ++xt3_warm_tab < 32u) {
        if (xt3_warm_tabs >> xt3_warm_tab & 1u) continue;
        if (Focalized_xt3TreeWarmTab(xt3_warm_tab)) return xt3_warm_start_page(XT3_PAGE_MENU, XT3_WARM_MENU);
        break;
    }
    xt3_warm_tab = 0;
    (void)Focalized_xt3TreeWarmTab(0);
    return xt3_warm_start_page(XT3_PAGE_MENU, XT3_WARM_MENU);
}

static int xt3_warm_stock_idle(void)
{
    return !FM_FEATURE_HIDDEN() && Focalized_xt3RootProbe.registered && !Focalized_xt3RootProbe.error &&
        !FM_FocalHost_failed() && !xt3_open && !FM_FocalHostXp4_stockOwnsDisplay && xt3_stays_in_rec() &&
        x70_menu_rec_without_active_menu();
}

/* The warm-up works on a hidden running session, or on a closed one the page's first frame step opens
 * hidden (the opener a first real open uses). The session stays open and hidden afterwards, so that
 * open reuses its glyph and atlas state; nothing is shown or published. */
static int xt3_warm_gl_usable(struct FM_GLDisplay *display)
{
    switch (FM_GLDisplay_state(display)) {
    case FM_GL_CLOSED:
    case FM_GL_OPENING:
        return 1;
    case FM_GL_RUNNING:
        return FM_GLDisplay_hidden(display);
    default:
        return 0;
    }
}

/* Whether stock has been at rest for a while: no request of the UI task without its answer, and the
 * shooting task's mailbox nearly empty. While stock starts, both tell that it is still at work. Asked
 * only on a body whose shooting task is known to lose messages; elsewhere the uptime alone decides. */
static int xt3_warm_stock_settled(unsigned int now)
{
    static unsigned int busy_ms;
    if (!FM_StockMessages_requestsWait()) return 1;
    if (Focalized_xt3StockRequestOpen() || !FM_StockMessages_receiverIdle()) busy_ms = now;
    return now - busy_ms >= XT3_WARM_STOCK_SETTLED_MS;
}

/* Each stock output pass, on the UI task: start the warm-up when everything is quiet, move from the
 * menu to Q once the hidden frames settle, stop on anything that is not REC with nothing open. */
static void xt3_warm_poll(void)
{
    unsigned int state = Focalized_xt3WarmRecord.state, now;
    int settled;
    struct FM_GLDisplay *display;
    if (state == XT3_WARM_DONE || state == XT3_WARM_GAVE_UP) return;
    display = FM_FocalRenderer_glDisplay();
    if (state == XT3_WARM_MENU || state == XT3_WARM_Q) {
        if (!xt3_warm_stock_idle() || !xt3_warm_gl_usable(display) || xt3_warm_mode != input_record_mode) {
            xt3_warm_abort(0);
            return;
        }
        now = FM_FocalHost_timestampMs();
        /* The frame step's depth step opens the hidden session; until it is up there is nothing to settle. */
        if (FM_GLDisplay_state(display) != FM_GL_RUNNING) {
            if (now - xt3_warm_page_ms >= XT3_WARM_PAGE_TIMEOUT_MS) xt3_warm_abort(1);
            else FM_FocalHost_schedule();
            return;
        }
        /* Settled: a hidden frame was built for this page and none for a while, or it took too long. */
        if (now - xt3_warm_page_ms < XT3_WARM_QUIET_MS) return;
        if (now - xt3_warm_page_ms < XT3_WARM_PAGE_TIMEOUT_MS &&
            (xpp_gl_hidden_frames_record == xt3_warm_page_frames ||
             now - xpp_gl_hidden_frame_ms_record < XT3_WARM_QUIET_MS)) return;
        if (state == XT3_WARM_Q || xt3_warm_tab || xt3_warm_lead) {
            if (!xt3_warm_next_tab()) xt3_warm_abort(1);
        } else xt3_warm_finish(XT3_WARM_DONE);
        return;
    }
    /* Back in REC after playback: the runtime may open its hidden session again. Stock stays in REC
     * for a while after the press (longer right after a shot); a warm-up started then reopened GL
     * under the gallery and only a second PLAY (closing it again) let the gallery through. */
    if (xt3_play_closed == 1u &&
        (ui_mode == 4u || FM_FocalHost_timestampMs() - xt3_play_ms >= XT3_PLAY_ENTRY_MS))
        xt3_play_closed = 2;
    if (xt3_play_closed == 2u && ui_mode == 3u && x70_menu_rec_without_active_menu()) {
        xt3_play_closed = 0;
        if (!xt3_open) FM_FocalHostXp4_stockOwnsDisplay = 0;
    }
    /* Idle or aborted: wait for the camera to be left alone. */
    now = FM_FocalHost_timestampMs();
    settled = xt3_warm_stock_settled(now);
    if (state == XT3_WARM_ABORTED && now - Focalized_xt3WarmRecord.end_ms < XT3_WARM_RETRY_MS) return;
    if (!settled || !xt3_camera_started(now) || now - xt3_last_key_ms < XT3_WARM_KEY_IDLE_MS ||
        (&MemoryCheck_bootScanned && !MemoryCheck_bootScanned) ||
        !FM_FocalHost_fontReady() || !xt3_warm_stock_idle() || !xt3_warm_gl_usable(display)) return;
    xt3_warm_frames_base = xpp_gl_hidden_frames_record;
    Focalized_xt3WarmRecord.start_ms = now;
    Focalized_xt3WarmRecord.end_ms = 0;
    Focalized_xt3WarmRecord.stock_turn_ms = 0;
    if (!xt3_warm_start_page(XT3_PAGE_Q, XT3_WARM_Q)) xt3_warm_abort(1);
}

/* A hidden session gets no stock output pass, so a one-shot timer drives the warm-up: it posts the
 * poll to the UI task and the poll's tick arms the next one until the warm-up is done or gave up. */
static void xt3_warm_tick(void);
static void xt3_warm_timer_due(void) { (void)x70_menu_post(xt3_warm_tick); }

static void xt3_warm_arm(void)
{
    (void)x70_timer_start(&xt3_warm_timer, X70_TIMER_ONESHOT, XT3_WARM_TICK_MS, xt3_warm_timer_due);
}

/* Playback: stock takes the display while the warm-up's hidden GL session is still open, and the
 * gallery took about 3 s to appear (instant with the page hidden). Close the session as stock's
 * handoff does; the warm-up runs again once the camera is back in REC. */
static void xt3_play_release(void)
{
    const unsigned int start = FM_FocalHost_timestampMs();
    const unsigned int warm_state = Focalized_xt3WarmRecord.state;
    if (xt3_open) {
        xt3_close();
    }
    FM_FocalHostXp4_stockOwnsDisplay = 1;
    xt3_play_closed = 1;
    xt3_play_ms = start;
    FM_FocalHost_close();
    if (warm_state == XT3_WARM_DONE) {
        /* The tick loop stopped at DONE: restart it for a fresh warm-up after the retry spacing. */
        xt3_warm_tabs = 0;
        Focalized_xt3WarmRecord.state = XT3_WARM_ABORTED;
        Focalized_xt3WarmRecord.end_ms = start;
        xt3_warm_arm();
    }
}

static void xt3_warm_tick(void)
{
    unsigned int state;
    xt3_warm_poll();
    state = Focalized_xt3WarmRecord.state;
    if (xt3_warm) FM_GLDisplay_pumpHidden(FM_FocalRenderer_glDisplay());
    if (state != XT3_WARM_DONE && state != XT3_WARM_GAVE_UP) xt3_warm_arm();
}

static void xt3_boundary(void)
{
    if (xt3_open == XT3_PAGE_MENU && xt3_tree && !xt3_warm && Focalized_xt3RecordModePending())
        FM_FocalHost_redraw();
    /* xt3_step waits for the frame of a page that opened. */
    if (xt3_open == XT3_PAGE_MENU && xt3_tree && xt3_shown && Focalized_xt3TreeAnswersOwed())
        FM_FocalHost_schedule();
    if (xt3_open == XT3_PAGE_Q && !xt3_warm && Focalized_xt3QuickIdle()) FM_FocalHost_redraw();
}
static unsigned int xt3_counts(unsigned int periods_ahead)
{
    return FM_FocalClock_fromMs(FM_FocalHost_timestampMs(), periods_ahead, 33u);
}
static const struct FM_FocalClock xt3_clock = {
    .boundary = xt3_boundary,
    .counts = xt3_counts,
};
extern const struct Focal_Artwork Focalized_xt3Artwork;

static const struct FM_FocalPage xt3_app = {
    .root = &xt3_root,
    .artwork = &Focalized_xt3Artwork,
    .touch = &Focalized_touchParams,
    .clock = &xt3_clock,
    .between_work = xt3_warm_stock_turn,
    .key_pressed = Focalized_inputIsPress,
    .key_released = Focalized_inputIsRelease,
    .resident = 1,
};

/* The one theme the pages draw with: the shared one, then the STOCK look's own assignments. Each
 * opening applies it again, for the look MENU STYLE names then. */
void Focalized_xt3ThemeApply(void)
{
    xt3_theme_storage = Focal_Theme_x100vi;
    xt3_theme_storage.assets = &xt3_theme_assets;
    /* The X100VI title spacing over the stock font's own correction, as on the X-T20. */
    xt3_theme_storage.title_tracking = 5;
    xt3_theme_storage.confirmation_title_tracking = 0;
    /* A long name stays clear of its value (FIX MOVIE CROP MAGNIFICATION and OFF read as one line). */
    xt3_theme_storage.label_value_clearance = 16;
    /* The SHOOTING MENU's raised group rows (MenuTabsPage groups a page only with a heading height). */
    xt3_theme_storage.grouped_menu = Focalized_groupedMenuStyle(&xt3_theme_storage);
#ifdef FOCAL_XT3_RAIL_ICON_GROW
    xt3_theme_storage.menu_rail_icon_grow = FOCAL_XT3_RAIL_ICON_GROW; /* the rail's icons fill the selected box */
#endif
    if (Focalized_xt3StyleGet() == FOCALIZED_XT3_STYLE_STOCK) Focalized_xt3MenuStockTheme(&xt3_theme_storage);
    else xt3_theme_storage.value_field_padding_horizontal = 6; /* DATE/TIME's wheels stand on one line */
}

static void xt3_start(void)
{
    int result;
    Focalized_xt3ThemeApply();
    result = FM_FocalHost_attachPage(&xt3_app);
    Focalized_xt3RootProbe.registered = result == 0;
    if (result) Focalized_xt3RootProbe.error = (unsigned int)(result < 0 ? -result : result);
    xt3_warm_arm();
}

XPP_LATE_START(xt3_start);
