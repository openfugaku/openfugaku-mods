/* What Focalized UI hands the runtime (struct FM_FocalPage). */
#include "runtime_app.h"
#include "assets.h"
#include "custom_wb.h"
#include "network_operation.h"
#include "focus_area.h"
#include "input_profile.h"
#include "root.h"
#include "shooting_layer.h"
#include "StockDisplay.h"
#include "rec_display.h"
#include "overlay.h"
#include "q_menu.h"
#include "focal_banners.h"
#include "fm_focal_host_frame.h"
#include "fm_focal_host_touch.h"
#include "fm_focal_host_display.h"
#include "focal_ui.h"
#include "stock_screen.h"
#include "fm_input.h"
#include "session_internal.h"
#include "touch_params.h"
#include "focalized_log.h"
#include "session_log.h"
#include "fm_log.h"
#include "frame_log.h"
#ifdef X70MOD_DEBUG
#include "telemetry.h"
#endif

#include "playback_operation.h"

/* ---- Keys --------------------------------------------------------------- */

/* The toolkit decides an open app's keys: the focused component, then its
 * ancestors, then the app's root responder. What remains is this root's:
 * keys while no app takes input and the style switch. */
static int deliver(unsigned int key, unsigned int phase, struct Focal_Event *event)
{
    const struct x70_menu_node *previous = event->kind == FOCAL_KEY ? 0 :
        Focalized_sessionStockSelectionRoot();
    int taken;
#ifdef X70MOD_DEBUG
    Focalized_telemetryInput(FRAME_INPUT_KEY, key, phase, 0, 0, 0);
#endif
    event->time_ms = FM_FocalHost_timestampMs();
    taken = FM_FocalHost_dispatch(event);
    if (taken && event->kind != FOCAL_KEY && !Focalized_sessionStockTransitionSound(previous))
        FM_FocalHost_inputSound();
    return taken;
}

/* Root commands use the same semantic bindings while stock has the display. */
static int capture(void)
{
    if (Focalized_sessionPhase != FOCALIZED_SESSION_CLOSED && !Focalized_customWbActive())
        Focalized_sessionFollowStockClose();
    return 0;
}

static int switch_style(void)
{
    if (FM_FocalDisplay_owner() == FM_FOCAL_DISPLAY_STOCK) return 0;
    if (Focalized_sessionAppOpen() ||
        ((Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED || Focalized_sessionPhase == FOCALIZED_SESSION_HANDING_OFF) &&
         Focalized_sessionStockActive())) {
        Focalized_requestStyle();
        return 1;
    }
    return 0;
}

static const struct {
    unsigned int key;
    int (*perform)(void);
} bindings[] = {
    {FOCALIZED_KEY_CAPTURE, capture},
    {FOCALIZED_KEY_MENU_STYLE, switch_style},
};

static int bound_key(unsigned int key)
{
    for (unsigned int i = 0; i < sizeof bindings / sizeof bindings[0]; ++i)
        if (bindings[i].key == key) return bindings[i].perform();
    return 0;
}

static int filter_key(unsigned int key, unsigned int phase, int taken);

/* While a key is decided: what it changes is laid out after it. */
static volatile unsigned int deciding_key;
int Focalized_sessionDecidingKey(void) { return READ(deciding_key) != 0; }

/* A press stock got keeps its repeats and release, also when an app opened
 * meanwhile. An app that took that release would leave the key down for
 * stock: its long Q press then opens its own Q editor, and a held key locks
 * the controls. An event GL takes in place of a held press (stock's long Q
 * press) hands that press's release to GL, and so does MENU/OK's release
 * that opens the menu (the menu ends stock's hold as its release would). */
#define STOCK_KEY_WORDS (FM_INPUT_KEY_NOTIFICATION_MIN / 32u)
static volatile unsigned int stock_keys[STOCK_KEY_WORDS];
/* The other side: a press GL took keeps its repeats and release too, also
 * when what took it has closed since. */
static volatile unsigned int taken_keys[STOCK_KEY_WORDS];

static int key_marked(const volatile unsigned int *keys, unsigned int key)
{
    return key < FM_INPUT_KEY_NOTIFICATION_MIN && (READ(keys[key / 32u]) >> (key % 32u) & 1u);
}

static void mark_key(volatile unsigned int *keys, unsigned int key, int marked)
{
    if (key >= FM_INPUT_KEY_NOTIFICATION_MIN) return;
    unsigned int bit = 1u << (key % 32u), word = READ(keys[key / 32u]);
    WRITE(keys[key / 32u], marked ? word | bit : word & ~bit);
}

/* BACK is stock's DISP on the shooting display. While the closed menu's
 * last frame is still on the panel, BACK is the menu's: the user is closing
 * a menu, and stock gets no DISP. */
static int back_over_menu(unsigned int key, unsigned int phase)
{
    struct Focal_Event event;
    if (!Focalized_inputIsPress(phase) || !Focalized_inputEvent(key, phase, &event) ||
        event.kind != FOCAL_BACK || !Focalized_sessionMenuOnPanel()) return 0;
    Focalized_inputDropKey(key);
    return 1;
}

/* While the driver moves stock's menu, a user's press the app leaves goes
 * nowhere, with its repeats and release; stock's cursor is the driver's. A
 * state of the body still reaches stock: it is not sent again. */
static int dropped_in_replay(unsigned int key)
{
    if (FM_Input_codeKind(key) != FM_INPUT_CODE_KEY || !Focalized_sessionStockReplaying()) return 0;
    Focalized_inputDropKey(key);
    return 1;
}

static int key(unsigned int key, unsigned int phase, int taken)
{
    int result;
    if (Focalized_sessionPlatformDriverKey(key, Focalized_inputIsRelease(phase))) return taken;
    if (!taken && !Focalized_inputIsPress(phase) && key_marked(stock_keys, key)) {
        if (Focalized_inputIsRelease(phase)) mark_key(stock_keys, key, 0);
        if (!Focalized_inputEntersMenu(key, phase, Focalized_sessionStockFocus())) return 0;
    }
    WRITE(deciding_key, 1);
    result = filter_key(key, phase, taken);
    WRITE(deciding_key, 0);
    if (Focalized_inputIsPress(phase)) {
        if (!result) result = back_over_menu(key, phase) || dropped_in_replay(key);
        mark_key(stock_keys, key, !result);
        mark_key(taken_keys, key, result && !taken);
        if (result) {
            mark_key(stock_keys, Focalized_inputContinuedKey(key), 0);
            if (!taken) mark_key(taken_keys, Focalized_inputContinuedKey(key), 1);
        }
    } else if (key_marked(taken_keys, key)) {
        if (Focalized_inputIsRelease(phase)) mark_key(taken_keys, key, 0);
        result = 1;
    }
    return result;
}

static int filter_key(unsigned int key, unsigned int phase, int taken)
{
    enum Focalized_SessionState state = Focalized_sessionPhase;
    struct Focal_Event event;
    int mapped = Focalized_inputEvent(key, phase, &event);
    unsigned int app_key = mapped && event.kind == FOCAL_KEY ? event.key : 0;
    int open = Focalized_sessionAppOpen() && Focalized_sessionMounted();

    /* The open app's keys in the event ring: presses and releases of keys,
     * no repeats and none of stock's notifications (session_log.c). */
    if (open && FM_Input_codeKind(key) == FM_INPUT_CODE_KEY)
        Focalized_logKey(key, phase, Focalized_inputIsPress(phase), Focalized_inputIsRelease(phase),
                         (unsigned int)state);

    /* Stock owns shutdown. Retire the menu too, or the display stays held
     * after Fuji accepts OFF. No component should consume the switch. */
    if (app_key == FOCALIZED_KEY_POWER_OFF) {
        if (Focalized_sessionAppOpen()) Focalized_sessionFollowStockClose();
        return taken;
    }

    if (state == FOCALIZED_SESSION_OPENING && Focalized_sessionOpeningQuickMenu()) {
        /* The mounted app can still be the warm Shooting menu. Only the
         * camera's physical leave keys get through while Q replaces it. */
        if (app_key == FOCALIZED_KEY_CAPTURE || app_key == FOCALIZED_KEY_PLAYBACK) {
            Focalized_qSessionEnd(0);
            Focalized_sessionRequestClose(0);
            return 0;
        }
        return taken || app_key == FOCALIZED_KEY_QUICK_MENU ||
            app_key == FOCALIZED_KEY_QUICK_MENU_RELEASE || Focalized_inputKeptFromStockScreen(key);
    }
    /* A row closed the menu: x70_menu_close's keys are stock's. */
    if (!taken && Focalized_sessionPlatformStockMenuClosing() && !Focalized_sessionNativePlaybackHeld()) return 0;
    if (!Focalized_inputIsPress(phase) && Focalized_sessionEntryKeyIsStock(key)) return taken;

    if (!open && Focalized_sessionStockReplaying()) return taken;
    if (open && Focalized_focusAreaActive())
        return taken || (!Focalized_focusAreaUsesNativeKeys() && mapped);
    /* The shared keyboard uses the usual Focal input path. Other network
     * pages still forward the physical controls to Fuji. */
    if (open && Focalized_networkOperationActive() && Focalized_networkOperationNativeKey &&
        !Focalized_networkEditing(Focalized_networkOperationView()->page))
        return taken || (!Focalized_networkOperationNativeKey(mapped ? &event : 0) && mapped);
    if (open && mapped && Focalized_playbackOperationConsumesKey &&
        Focalized_playbackOperationConsumesKey(&event)) return 1;
    if (open && mapped && Focalized_playbackOperationUsesNativeKey &&
        Focalized_playbackOperationUsesNativeKey(&event))
        return taken;
    /* Only the surface Focal owns takes keys. A registered overlay that stays
     * shown while stock's menu is up does not make the shooting layer show. */
    if (!open && !FM_FocalHost_displayHidden() &&
        Focalized_overlayKey(key, phase)) return 1;
    if (open || (Focalized_shootingLayerShown() &&
                 !FM_FocalHost_displayHidden())) {
        if (mapped) event.priority_only = !open;
        if (mapped && (taken || Focalized_inputIsPress(phase) || event.kind == FOCAL_KEY) &&
            deliver(key, phase, &event)) return 1;
        if (bound_key(app_key)) return 1;
        /* A shot is the app's or stock's whole: its full press goes where
         * its half-press went. */
        if (open) return Focalized_inputOpenAppKey(key, phase,
                taken || key_marked(taken_keys, Focalized_inputHalfPress(key)));
    }
    if (bound_key(app_key)) return 1;
    if (state == FOCALIZED_SESSION_CLOSING) return Focalized_sessionKeepMenu(key, phase);
    if (state == FOCALIZED_SESSION_CLOSED) {
        /* Stock accepts or refuses MENU and runs its entry policy; GL takes
         * stock's long Q press itself (it opens Q before stock's editor). */
        return Focalized_sessionOpenMenu(key, phase);
    }
    return 0;
}

static void key_result(unsigned int key, unsigned int phase, int consumed)
{
    Focalized_sessionEntryResult(key, phase, consumed);
}

/* The overlay owns the surface only while the session is closed over live
 * view. App sessions retain their existing ownership and include the overlay. */
static int shooting_layer_declared, overlay_surface, session_over_picture, session_over_live_view;

/* Over live view stock would take the overlay's touches as touch shots or
 * touch AF; it gets none while the overlay owns the surface. */
static unsigned int touch_control = ~0u;
static unsigned int touch_control_id(void)
{
    unsigned int i;
    if (touch_control != ~0u) return touch_control;
    for (i = 0; i < FM_Input_controlCount(); ++i) {
        struct FM_InputControl control;
        if (FM_Input_control(i, &control) && control.kind == FM_INPUT_TOUCH) {
            touch_control = control.id;
            break;
        }
    }
    return touch_control;
}
static void take_stock_touches(int owned)
{
    unsigned int control = touch_control_id();
    if (control == ~0u) return;
    if (owned) (void)FM_Input_take(control);
    else FM_Input_give(control);
}
/* Stock's shooting display is past live view, in a shot. UI task. */
static int shot_shown;
static void set_overlay_surface(int owned)
{
    /* Stock takes touches itself through a shot (the image review). */
    static int touches;
    const int take = owned && !shot_shown;
    overlay_surface = owned;
    if (take == touches) return;
    touches = take;
    take_stock_touches(take);
}

/* A session's app shown over stock's shooting display keeps its touches from
 * stock in the same way, covers stock's focus frame, which stock draws with
 * the display's rectangle overlay rather than in its OSD, and has live view
 * run as it does under stock's own menu. */
static void set_session_over_picture(int shown, int live)
{
    if (shown != session_over_picture) {
        session_over_picture = shown;
        take_stock_touches(shown);
        Focalized_sessionPlatformWithholdStockMarks(shown);
    }
    session_over_live_view = live;
    Focalized_sessionPlatformCoverLiveView(live);
}

/* Set on stock's overlay task, applied on the UI task, which alone claims,
 * releases and reads the capture. */
static volatile int capture_wanted;

static int native_foreground_shown(void)
{
    /* Focal overlays can reserve the stock layer through the same registry. */
    return !Focalized_overlayShown() && Focalized_sessionPlatformStockForeground();
}

int Focalized_sessionOwnsScreen(void)
{
    return READ(Focalized_sessionPhase) == FOCALIZED_SESSION_OPEN &&
        FM_FocalDisplay_owner() != FM_FOCAL_DISPLAY_STOCK && !FM_FocalHost_displayHidden();
}

static volatile int stock_under_session;

/* Only a frame stock rendered although its render was skipped under the
 * session: one already on its way as the session opened is not under it
 * (kit 152d: MENU's first frame, 9 ms before any flip of GL's). */
void Focalized_stockFramePresented(void)
{
    if (Focalized_sessionOwnsScreen() && Focalized_sessionPlatformStockRenderSkipped() &&
        FM_FocalHost_displayState() == FM_FOCAL_DISPLAY_RUNNING) {
        stock_under_session = 1;
        FM_FocalHost_schedule();
    }
}

int Focalized_overlayCoversStock(void)
{
    return overlay_surface && !FM_FocalHost_displayHidden() &&
        !FM_FocalHost_failed() && !native_foreground_shown();
}

/* Stock moved to an output Focal does not draw under the open menu. */
static int menu_is_stocks(void)
{
    const enum FM_FocalDisplayReason reason = FM_FocalDisplay_reason();
    return FM_FocalDisplay_owner() == FM_FOCAL_DISPLAY_STOCK &&
        (reason == FM_FOCAL_DISPLAY_REASON_OUTPUT_CHANGE || reason == FM_FOCAL_DISPLAY_REASON_OUTPUT_NOT_DRAWN ||
         reason == FM_FOCAL_DISPLAY_REASON_OUTPUT_STUCK) &&
        Focalized_sessionPhase == FOCALIZED_SESSION_OPEN;
}

void Focalized_overlayObserve(int shooting)
{
    int shown = Focalized_shootingLayerShown();
    int foreground = native_foreground_shown();
    int capture_shooting = shooting && !foreground;
    /* Stock draws only its shooting display again once the output changed. */
    if (!shooting && Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED &&
        FM_FocalDisplay_held() != FM_FOCAL_DISPLAY_FREE) {
        FM_FocalDisplay_hold(FM_FOCAL_DISPLAY_FREE);
        Focalized_sessionPlatformWithholdRender(0);
    }
    /* A stock foreground painter owns its complete scene. */
    if (capture_shooting != capture_wanted) {
        capture_wanted = capture_shooting;
        FM_FocalHost_schedule();
    }
    if (shown != shooting_layer_declared || menu_is_stocks() ||
        (Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED &&
         (shown && !foreground && (shooting || Focalized_overlayCoversRecordScreen() ||
                                    Focal_bannersCoverAnyScreen())) != overlay_surface) ||
        (Focalized_sessionPhase != FOCALIZED_SESSION_CLOSED &&
         (shooting && !FM_FocalHost_displayHidden()) != session_over_live_view))
        FM_FocalHost_schedule();
}

/* Debug trace for the first-MENU bug: each change of stock's screen, the
 * overlay, the GL surface and the menu style, as seen by the frame step. */
static unsigned int logged_scene = ~0u;
static void log_scene(unsigned int screen, int shown)
{
    unsigned int value = screen | (unsigned int)shown << 8 | (unsigned int)overlay_surface << 9 |
        (unsigned int)FM_FocalHost_displayHidden() << 10 |
        (unsigned int)FM_FocalHost_displayState() << 12 |
        Focalized_sessionPlatformStyleWord() << 16 | (unsigned int)Focalized_sessionPhase << 24;
    if (value == logged_scene) return;
    logged_scene = value;
    FM_LOG_TEXT("FUI scene", value);
}

/* An overlay over live view leaves before stock republishes the display it
 * withheld (emulator: about 50 ms after the welcome sheet closes). Releasing
 * GL in that gap closed the compositor only to reopen it for stock's next
 * frame, leaving live view without its information for about 300 ms. GL
 * stays up until stock's display can be drawn, for at most this long. */
#define STOCK_REDRAW_WAIT_MS 200u
static int overlay_was_shown, stock_redraw_waiting;
static unsigned int stock_redraw_deadline;

static int stock_redraw_due(const struct Focalized_StockState *stock, int overlay_left)
{
    if (overlay_left && Focalized_stockDisplayHeld() && stock->screen == FOCALIZED_STOCK_SHOOTING) {
        stock_redraw_waiting = 1;
        stock_redraw_deadline = FM_FocalHost_timestampMs() + STOCK_REDRAW_WAIT_MS;
    }
    if (stock_redraw_waiting && (int)(FM_FocalHost_timestampMs() - stock_redraw_deadline) >= 0)
        stock_redraw_waiting = 0;
    if (stock_redraw_waiting) FM_FocalHost_schedule();
    return stock_redraw_waiting;
}

static enum FM_FocalStep step(void)
{
    struct Focalized_StockState stock;
    enum FM_FocalStep result;
    int failure_latched = FM_FocalHost_failed();
    int shown;
    Focalized_recDisplayStep();
    shown = Focalized_shootingLayerShown();
    Focalized_stepStyle();
    /* Stock's menu goes on at the app's row; back on the LCD the app takes
     * it over there. */
    if (menu_is_stocks()) Focalized_sessionReleaseToStock();
    if (__sync_lock_test_and_set(&stock_under_session, 0) && !FM_FocalHost_failed())
        FM_FocalHost_fail(FOCALIZED_SESSION_ERROR_STOCK_UNDER_SESSION);
    result = Focalized_sessionStep();
    if (shown != shooting_layer_declared) {
        shooting_layer_declared = shown;
        FM_FocalHost_changed();
        result = FM_FOCAL_LAYOUT;
    }
    Focalized_stockDisplayStep(capture_wanted);
    const int overlay_left = overlay_was_shown && !Focalized_overlayShown();
    overlay_was_shown = Focalized_overlayShown();
    Focalized_stockClassify(&stock);
    shot_shown = stock.screen != FOCALIZED_STOCK_SHOOTING && Focalized_stockShootingDisplay(&stock);
    Focalized_sessionStockScreenChanged(stock.screen, failure_latched);
    log_scene(stock.screen, shown);
    if (Focalized_sessionPhase != FOCALIZED_SESSION_CLOSED) {
        set_overlay_surface(0);
        /* An open menu is hidden only while stock changes the output. */
        const int visible = !FM_FocalHost_displayHidden() ||
            (session_over_picture && Focalized_sessionPhase == FOCALIZED_SESSION_OPEN);
        const int live = visible &&
            (stock.screen == FOCALIZED_STOCK_SHOOTING || Focalized_customWbActive() ||
             Focalized_focusAreaActive());
        /* Publish the Q context before reducing live view. The native live-view
         * update would otherwise leave a record change pending at Q admission. */
        set_session_over_picture(live || (visible && Focalized_sessionNativePlaybackHeld()),
                                 live && !Focalized_sessionOpeningQuickMenu());
        return result;
    }
    set_session_over_picture(0, 0);
    /* Over nothing of ours, the next menu opens on the output there is now. */
    (void)Focalized_sessionPlatformMatchOutput();
    /* A captured stock frame means stock's shooting display is the surface
     * under the layer, even when stock classifies its warning screen apart. */
    if (shown && !native_foreground_shown() && (stock.screen == FOCALIZED_STOCK_SHOOTING ||
                  Focalized_stockDisplayShown() || Focalized_recDisplayShown() ||
                  Focalized_overlayCoversRecordScreen() || Focal_bannersCoverAnyScreen()) &&
        !FM_FocalHost_failed() && !FM_FocalHost_tearingDown()) {
        enum FM_FocalDisplayState display_state = FM_FocalHost_displayState();
        if ((display_state == FM_FOCAL_DISPLAY_RUNNING || display_state == FM_FOCAL_DISPLAY_OPENING ||
             display_state == FM_FOCAL_DISPLAY_CLOSED) &&
            FM_FocalHost_displayHidden()) {
            int error = FM_FocalHost_show();
            if (error < 0) FM_FocalHost_fail(error);
            else if (error > 0) FM_FocalHost_schedule();
            else {
                set_overlay_surface(1);
                FM_FocalHost_touchOpen();
                FM_FocalHost_redraw();
                result = FM_FOCAL_LAYOUT;
            }
        } else if (!FM_FocalHost_displayHidden()) {
            /* A deferred show can become visible between steps. Take touch
             * ownership on that transition just as for an immediate show. */
            if (!overlay_surface) FM_FocalHost_touchOpen();
            set_overlay_surface(1);
        }
    } else {
        if (overlay_surface) FM_FocalHost_touchClose();
        if (!FM_FocalHost_givenToStock() && !stock_redraw_due(&stock, overlay_left))
            FM_FocalHost_release();
        set_overlay_surface(0);
    }
    return result;
}

static const struct FM_FocalWarm warm = {
    .keep = Focalized_sessionKeepsWarm,
    .stays = Focalized_sessionWarmStays,
    .start_key = Focalized_sessionStockStartKey,
    .mount = Focalized_sessionMount,
    .mounted = Focalized_sessionMounted,
    .retire = Focalized_sessionObserveWarm,
    .changes = FM_FOCAL_CHANGE_SETTINGS | FM_FOCAL_CHANGE_LANGUAGE |
        FM_FOCAL_CHANGE_STOCK,
};

extern int FM_MenuAnimations_reduceMotion(void) __attribute__((weak));

/* 1 where the body's menus change in one step, without the toolkit's
 * timed page slides and panel motion (Focal_setReducedMotion): the X-E5's
 * stock menu does not animate, and its software renderer pays a full
 * layout and draw for every frame of a slide. 0 leaves the choice to the
 * MENU ANIMATIONS mod. */
__attribute__((weak))
int Focalized_reduceMotion(void)
{
    return 0;
}

static int reduce_motion(void)
{
    return Focalized_reduceMotion() ||
        (FM_MenuAnimations_reduceMotion && FM_MenuAnimations_reduceMotion());
}

static const struct FM_FocalRoot root = {
    .reduce_motion = reduce_motion,
    .key = key,
    .key_result = key_result,
    .step = step,
    .component = Focalized_sessionComponent,
    .stop = Focalized_sessionStop,
    .failed = Focalized_sessionRecover,
};

#ifdef X70MOD_DEBUG
static const struct FM_FocalObserver observer = {
    .prepare = Focalized_telemetryPrepare,
    .layout_end = Focalized_telemetryLayoutEnd,
    .transition = Focalized_telemetryTransition,
    .model = Focalized_telemetryModel,
    .vector_rasterized = Focalized_telemetryVectorRasterized,
    .draw_begin = Focalized_telemetryDrawBegin,
    .draw_end = Focalized_telemetryDrawEnd,
    .build_start = Focalized_telemetryBuildStart,
    .build_end = Focalized_telemetryBuildEnd,
    .workload = Focalized_telemetryWorkload,
    .built = Focalized_telemetryBuilt,
    .presented = Focalized_telemetryPresented,
    .gl_event = Focalized_telemetryGLEvent,
    .touch_sample = Focalized_telemetryTouchSample,
};
#endif

/* What a build whose generation brings neither names (mod.json): the frames
 * provider, and the host's storage (xp5/camera.c). */
#ifdef FOCALIZED_FRAMES
extern const struct FM_FocalFrames FOCALIZED_FRAMES;
#endif
#ifdef FOCALIZED_XP5_RUNTIME_STORAGE
extern uint64_t Focalized_xp5Storage[];
#endif

const struct FM_FocalPage Focalized_runtimeApp = {
    .root = &root,
    .warm = &warm,
#ifdef FOCALIZED_FRAMES
    .frames = &FOCALIZED_FRAMES,
#endif
#ifdef FOCALIZED_XP5_RUNTIME_STORAGE
    .storage = Focalized_xp5Storage,
    .storage_bytes = FOCALIZED_XP5_RUNTIME_STORAGE,
#endif
    .artwork = &Focalized_artwork,
    .touch = &Focalized_touchParams,
    .clock = &Focalized_presentationClock,
    .key_pressed = Focalized_inputIsPress,
    .key_released = Focalized_inputIsRelease,
    .key_has_release = Focalized_inputHasRelease,
    .touch_log = Focalized_logTouchInstall,
#ifdef X70MOD_DEBUG
    .observer = &observer,
#else
    .observer = &Focalized_frameLog,
#endif
};
