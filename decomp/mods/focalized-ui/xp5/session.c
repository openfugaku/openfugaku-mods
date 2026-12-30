/* The session's stock side on X-Processor 5 bodies, for the menu over
 * stock's shooting display: stock's own menu stays closed beneath the app,
 * so there is no stock menu to open, position, follow or close, and every
 * step that would drive one answers that stock is already where the session
 * wants it. Emulator only so
 * far: nothing here has run on a camera. */
#include <string.h>
#include "fm_actions.h"
#include "fm_input.h"
#include "fm_input_keys.h"
#include "fm_menu.h"
#include "fm_menu_revision.h"
#include "fm_stock_diagnostics.h"
#include "fm_stock_menu_aim.h"
#include "fm_stock_menu_tree.h"
#include "fm_stock_settings.h"
#include "fm_tasks.h"
#include "fm_focal_host.h"
#include "stock_watch.h"
#include "xp5_diagnostics.h"
#include "host_settings.h"
#include "q_menu.h"
#include "session.h"
#include "session_internal.h"
#include "session_platform.h"
#include "xp5_prewarm.h"
#include "xp5_timing.h"
#include "xp5_style.h"

/* Stock's display updates that ended since boot (camera.c). */
extern unsigned int Focalized_xp5StockUpdates;

struct Focalized_Xp5StockWatch Focalized_xp5StockWatch;

/* A full read at most this long after the last while the app is open: a
 * setting stock holds now (a dial), or its hold let go, without a word of
 * stock's state telling it (focal-card.md section 20's policy). */
#ifndef FOCALIZED_XP5_REST_PERIOD_MS
#define FOCALIZED_XP5_REST_PERIOD_MS 1000u
#endif

/* What the last full read found: a change allowed (`known`), with stock's
 * shooting screen state word, the menu's revision and the time then; and
 * whether a state of the body went to stock since. */
static struct {
    uint32_t known, screen, revision, read_ms, state_due;
} rest;

/* Stock takes a change of a setting in the shooting display at rest only
 * (lib/stock-settings/xp5/menu-values): the one located answer to "stock
 * shows the shooting display with nothing open". A setting a dial holds
 * (FILM SIMULATION with the film dial off C) is never allowed, so any of
 * the settings the part changes answers. Each read asks stock's menu
 * tables (a camera spends 15 to 20 ms on one, section 20). */
static int read_rest(void)
{
    const struct FM_StockSetting *const settings[] = {
        FM_SETTING(WhiteBalance), FM_SETTING(FilmSimulation), FM_SETTING(DynamicRange),
    };
    struct FM_StockDiagnosticsUi ui = {0, 0};
    unsigned int index;
    int allowed = 0;
    ++Focalized_xp5StockWatch.full;
    for (index = 0; !allowed && index < sizeof settings / sizeof settings[0]; ++index) {
        struct FM_SettingRead read;
        const struct FM_SettingRef ref = {settings[index], FM_SETTING_LIVE, 0, 0};
        ++Focalized_xp5StockWatch.reads;
        allowed = FM_StockSettingsRead(FM_StockSettingsBody(), ref, FM_SETTING_UI_READ, &read)
                == FM_SETTING_READ_OK && read.availability.allowed;
    }
    /* The service allows a change only while stock's shooting screen state
     * word holds the value of the shooting display at rest: with a change
     * allowed, the word now is that value. */
    rest.known = allowed && FM_StockDiagnostics_ui(&ui);
    rest.screen = ui.screen;
    rest.revision = FM_Menu_revision();
    rest.read_ms = FM_FocalHost_timestampMs();
    rest.state_due = 0;
    return allowed;
}

/* For the steps taken ahead of the first opening (prewarm.c): one full read,
 * and stock's shooting screen state word when it found the display at rest. */
int Focalized_xp5RestRead(unsigned int *screen)
{
    const int allowed = read_rest() && rest.known;
    *screen = rest.screen;
    rest.known = 0;
    return allowed;
}

/* The UI message the key filters are deciding, as the watch below (the
 * first filter to see each message) found it: whether one is being decided,
 * and whether it is MENU/OK's press, the only message at which the closed
 * app can open. The result observer ends it after the chain. */
static struct {
    uint32_t deciding, opens, task;
} message;

/* The task running now (the UI task decides messages; a display update's
 * question on another task is no message's). */
static uint32_t running_task(void)
{
    struct FM_TaskRunning running = {0};
    return FM_Tasks_current(&running) ? (uint32_t)running.task : 0u;
}

/* Is stock's shooting display at rest? While the app is open: one load of
 * stock's shooting screen state word against its value at the last full
 * read that allowed a change; a full read only when one is due (a state
 * of the body went to stock since, the menu was read again, the period
 * passed, or the word cannot be read). A word that differs is a leave with
 * no read. With the app closed a question at MENU/OK's press (the one
 * message that can open it) or outside the key filters is a full read; one
 * at any other UI message is answered "not at rest" with no read. Nothing
 * is kept for the next opening. */
static int shooting_at_rest(void)
{
    struct FM_StockDiagnosticsUi ui = {0, 0};
    struct Focalized_Xp5StockWatch *watch = &Focalized_xp5StockWatch;
    ++watch->rests;
    if (Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED && message.deciding && !message.opens &&
        message.task == running_task()) {
        /* The closed app asks at every UI message it is shown (the
         * runtime's entry test reads the focus before it looks at the key),
         * but only MENU/OK's press can open it. A full read costs three of
         * stock's settings reads, 15 to 20 ms each on the camera, on stock's
         * UI task inside its receive: at every message of stock's own
         * screens (its DRIVE menu with a key held: about 20 a second) that
         * was more time than the task has. Any other message is answered
         * "not at rest" with no read; nothing is kept for the next one. */
        ++watch->skipped;
        rest.known = 0;
        return 0;
    }
    if (Focalized_sessionPhase != FOCALIZED_SESSION_OPEN) {
        rest.known = 0;
        return read_rest();
    }
    if (!rest.known || !FM_StockDiagnostics_ui(&ui)) {
        ++watch->opened;
        return read_rest();
    }
    if (ui.screen != rest.screen) return 0;
    if (rest.state_due) {
        ++watch->state;
        return read_rest();
    }
    if (FM_Menu_revision() != rest.revision) {
        ++watch->revision;
        return read_rest();
    }
    if (FM_FocalHost_timestampMs() - rest.read_ms >= FOCALIZED_XP5_REST_PERIOD_MS) {
        ++watch->timer;
        return read_rest();
    }
    return 1;
}

/* Stock left the shooting display at rest by itself while the app is open
 * over it: a cable, the power switch, its own automatic power off, a half
 * press it works on. The app takes every key of the body, so none of these
 * comes from a key stock got behind the app. While stock still works on a
 * change the app handed it (lib/stock-menu-tree), the screen's rest is that
 * change's, not a leave: the change ends first, and the app follows. */
static int stock_left_rest(void)
{
    return Focalized_sessionPhase != FOCALIZED_SESSION_CLOSED && !FM_StockMenuTree_changing() &&
        !shooting_at_rest();
}

void Focalized_stockClassify(struct Focalized_StockState *out)
{
    memset(out, 0, sizeof *out);
    /* While the app is open over the shooting display stock stays on it
     * until it leaves by itself; then it is on a screen of its own
     * (FOCALIZED_STOCK_OTHER), and the keys the app leaves are stock's. */
    if (Focalized_sessionPhase != FOCALIZED_SESSION_CLOSED ? !stock_left_rest() : shooting_at_rest()) {
        out->screen = FOCALIZED_STOCK_SHOOTING;
        out->mode = FOCALIZED_STOCK_MODE_RECORD;
        out->root = FOCALIZED_STOCK_ROOT_SHOOTING;
    }
}

/* XP5 draws no stock display through the layer, so a shot is stock's. */
int Focalized_stockShootingDisplay(const struct Focalized_StockState *state)
{
    return state->screen == FOCALIZED_STOCK_SHOOTING;
}

/* At rest no frame step runs while the app is open, but every UI message
 * passes the key filters on stock's UI task, before stock reads it. This
 * filter runs before the runtime's (it is registered after it) and takes
 * nothing: when stock has left the shooting display at rest, the app is
 * asked to close (the next frame step closes it, leaving stock where it
 * is), and the message, like every one after it, stays stock's. A message
 * that is no key (stock's notifications, among them the camera side's
 * answers) is the moment to ask how a change of the app's ended, as a
 * display update is (camera.c). */
static int watch_stock(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation;
    ++Focalized_xp5StockWatch.all;
    message.opens = phase == FM_INPUT_KEY_PRESS && FM_Input_keyRole(code) == FM_InputKey_MENU_OK;
    message.task = running_task();
    message.deciding = 1;
    /* Someone is at the camera (a key, a dial, a half press): nothing is
     * prepared beside them. One store, no read of stock. */
    if (FM_Input_codeKind(code) != FM_INPUT_CODE_OTHER) Focalized_xp5PrewarmKey();
    /* A key's press inside the app, and the MENU/OK that may open it: its
     * time, for DIAGNOSTICS > TIMES. One read of the processor's counter. */
    if (phase == FM_INPUT_KEY_PRESS && FM_Input_codeKind(code) == FM_INPUT_CODE_KEY &&
        (Focalized_sessionPhase != FOCALIZED_SESSION_CLOSED || message.opens))
        Focalized_xp5TimingKey(code, Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED);
    /* Closed: nothing more. The camera stopped answering when this path
     * read stock at every UI message,
     * and the DIAGNOSTICS page's note below is not on it. */
    if (Focalized_sessionPhase == FOCALIZED_SESSION_CLOSED) {
        /* What the tree and the catalog kept of stock's answers is of no
         * later message (the steps ahead of an opening read rows too): a
         * store, no read of stock. */
        FM_StockMenuTree_forget();
        return 0;
    }
    Focalized_xp5DiagMessage(message.task, code, phase);
    /* A state of the body (a dial, the eye sensor, a cable) goes to stock:
     * the next question reads stock again. */
    if (FM_Input_codeKind(code) == FM_INPUT_CODE_STATE) {
        rest.state_due = 1;
        FM_StockMenuTree_forget();
    }
    if (phase == FM_INPUT_KEY_PRESS && FM_Input_codeKind(code) == FM_INPUT_CODE_OTHER)
        FM_StockMenuTree_serve(0);
    if (Focalized_sessionPhase != FOCALIZED_SESSION_OPEN) return 0;
    ++Focalized_xp5StockWatch.messages;
    if (stock_left_rest()) {
        ++Focalized_xp5StockWatch.left;
        Focalized_sessionRequestClose(1);
    }
    return 0;
}

/* After the whole chain decided a message: questions asked from here on (a
 * frame step, a display update) are no message's. */
static void watch_decided(unsigned int code, unsigned int operation, unsigned int phase, int consumed)
{
    (void)code;
    (void)operation;
    (void)phase;
    (void)consumed;
    message.deciding = 0;
    message.opens = 0;
}

int Focalized_xp5StockWatchStart(void)
{
    if (FM_Input_keyFilterResultRegister(watch_decided))
        return FOCALIZED_SESSION_ERROR_KEY_FILTER_REGISTER;
    return FM_Input_keyFilterRegister(watch_stock) ? FOCALIZED_SESSION_ERROR_KEY_FILTER_REGISTER : 0;
}

/* MENU STYLE: the app's own setting on this generation (style.c), saved on
 * the SD card; no stock setting holds it. The app is the FUJIMOD menu
 * wherever it opens, and stock's menu is STOCK's. No key switches the
 * style in place (the X70's side Fn): the row does. */
int Focalized_fujimodStyle(void) { return Focalized_xp5StyleFujimod(); }
int Focalized_replacesStockMenu(void) { return Focalized_xp5StyleFujimod(); }
enum Focalized_AppChoice Focalized_styleApp(void) { return FOCALIZED_APP_MENU; }
void Focalized_requestStyle(void) {}
void Focalized_stepStyle(void) { Focalized_xp5StyleStep(); }
unsigned int Focalized_sessionPlatformStyleWord(void) { return (unsigned int)Focalized_xp5StyleFujimod(); }

/* No observer of stock's scenes: the classifier reads stock when asked. */
unsigned int Focalized_sessionPlatformObserverStackBytes(void) { return 0; }
int Focalized_sessionPlatformObserverStack(unsigned char **stack) { *stack = 0; return 0; }
int Focalized_sessionPlatformObserve(void *stack) { (void)stack; return 0; }
void Focalized_sessionPlatformBoot(void) {}
/* Stock composed its display without the app's pictures: two of stock's
 * display updates have passed since the last one at which they were shown
 * (the first may still carry them; camera.c counts both). */
extern unsigned int Focalized_xp5PicturesShownUpdate;
int Focalized_sessionPlatformStockShown(void)
{
    return FM_FocalHost_displayHidden() &&
        Focalized_xp5StockUpdates - Focalized_xp5PicturesShownUpdate >= 2u;
}

/* Stock's display stays stock's: the app's pictures cover it (the pictures
 * provider), and nothing of stock's output is withheld or reduced. */
void Focalized_sessionPlatformWithholdStockOutput(void) {}
void Focalized_sessionPlatformCoverLiveView(int covered) { (void)covered; }
void Focalized_sessionPlatformWithholdStockMarks(int withheld) { (void)withheld; }
int Focalized_sessionPlatformStockForeground(void) { return 0; }
void Focalized_sessionPlatformWithholdRender(int withheld) { (void)withheld; }
int Focalized_sessionPlatformStockRenderSkipped(void) { return 0; }
void Focalized_sessionPlatformMenuSceneReleased(void) {}
/* Pictures follow stock's output in the provider (runtime-pictures). */
int Focalized_sessionPlatformMatchOutput(void) { return 0; }
int Focalized_sessionPlatformReserveStockDisplay(int (*hides)(void)) { (void)hides; return 0; }

/* No stock menu driver sends keys. */
int Focalized_sessionPlatformDriverKey(unsigned int key, int release)
{
    (void)key;
    (void)release;
    return 0;
}
int Focalized_sessionPlatformStockMenuClosing(void) { return 0; }

/* The boot screen is the X70's. */
int Focalized_bootScreenShown(void) { return 0; }
void Focalized_bootScreenDismiss(void) {}

/* Stock's menu is never open beneath the app. */
int Focalized_sessionStockActive(void) { return 0; }
int Focalized_sessionStockOnOwnScreen(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    return state.screen == FOCALIZED_STOCK_SHOOTING;
}
int Focalized_sessionStockSettledOnOwnScreen(void) { return Focalized_sessionStockOnOwnScreen(); }
/* A leave is seen at a UI message by the watch above, which asks the close. */
int Focalized_sessionStockLeft(void) { return 0; }
void Focalized_sessionStockSaveSelection(void) {}
int Focalized_sessionStockReplaying(void) { return 0; }
int Focalized_sessionStockActivationPending(void) { return 0; }
enum Focalized_InputFocus Focalized_sessionStockFocus(void)
{
    struct Focalized_StockState state;
    Focalized_stockClassify(&state);
    return state.screen == FOCALIZED_STOCK_SHOOTING ? FOCALIZED_INPUT_SHOOTING
        : FOCALIZED_INPUT_STOCK_SCREEN;
}
int Focalized_sessionStockClaims(unsigned int scene) { (void)scene; return 0; }

/* The menu opens at the tree's root with no row of stock's to stand on.
 * While the other tabs' layouts are made ahead (prewarm.c), the hidden app's
 * start is the tab and the row of the place being made; a key ends that
 * before any opening is decided. */
static int root_place(struct Focalized_AppOpening *place)
{
    const unsigned int aim = Focalized_xp5AheadAim();
    memset(place, 0, sizeof *place);
    place->root = FM_Menu_getRootId();
    place->row = FM_MENU_NONE;
    place->option = FM_ACTION_NONE;
    if (place->root == FM_MENU_NONE) return FOCALIZED_SESSION_ERROR_MENU_BUILD;
    if (aim) {
        uint32_t page = FM_MENU_NONE, row = FM_MENU_NONE;
        if (Focalized_xp5AheadPlaceNodes(aim - 1u, &page, &row)) {
            place->path[place->depth++] = page;
            place->row = row;
        }
    }
    return 0;
}
int Focalized_sessionStockPrimePlace(struct Focalized_AppOpening *place) { return root_place(place); }
int Focalized_sessionStockOpenPlace(struct Focalized_AppOpening *place) { return root_place(place); }
int Focalized_sessionStockLocate(struct Focalized_AppOpening *place) { return root_place(place); }
const struct x70_menu_node *Focalized_sessionStockNode(void) { return 0; }
const struct x70_menu_node *Focalized_sessionStockOpeningRoot(void) { return 0; }
const struct x70_menu_node *Focalized_sessionStockSelectionRoot(void) { return 0; }
/* One start, and one more for each place the app is laid out at ahead:
 * mounted at such a place it is not at its start once the place has ended. */
unsigned int Focalized_sessionStockStartKey(void) { return 1u + Focalized_xp5AheadAim(); }
void Focalized_sessionStockSelect(uint32_t row, uint32_t option, int rail)
{
    (void)row;
    (void)option;
    (void)rail;
}
void Focalized_sessionStockRestoreSavedRow(void) {}
void Focalized_sessionStockHoldSelection(void) {}
void Focalized_sessionStockKeepSelection(void) {}
const struct Focalized_MenuItem *Focalized_sessionStockCaptureSelection(unsigned int *tab_rail)
{
    if (tab_rail) *tab_rail = 0;
    return 0;
}

/* A row whose screen stock draws itself (DATE/TIME, TONE CURVE, FUNCTION
 * (Fn) SETTING) or that runs a command of stock's (FORMAT): menu_root.c
 * shows it as a handoff where stock's menu can be opened at it. OK writes
 * stock's remembered menu position for the row (or the row above it that
 * opens its page) while the app is still open and stock's shooting
 * display at rest; the app then closes and stock gets one MENU/OK once the
 * user's key is up, the STOCK MENU path (style.c), and stock's menu opens
 * on the row. What stock remembered before is put back at the next opening
 * of the app (fm_stock_menu_aim.h: a page whose row stock never remembered
 * keeps the handoff's row). An option of stock's screen is refused. */
struct Focalized_Xp5HandoffState Focalized_xp5HandoffState;
static struct FM_StockMenuMark handoff_before;

int Focalized_sessionShowStockScreen(uint32_t row)
{
    struct Focalized_Xp5HandoffState *state = &Focalized_xp5HandoffState;
    struct FM_StockMenuMark before;
    FM_MenuId at = FM_MENU_NONE;
    int answer;
    ++state->asked;
    if (!Focalized_sessionAppOpen()) return -1;
    answer = FM_StockMenuTree_openStockAt(row, &at, &before);
    state->last_row = row;
    state->last_at = at;
    state->last_answer = answer;
    if (answer != 1) {
        ++*(answer == FM_STOCK_MENU_AIM_BUSY ? &state->busy : &state->refused);
        return -1;
    }
    /* The user's own position, from before the first of several handoffs
     * the app was not opened between. */
    if (!handoff_before.count) handoff_before = before;
    ++state->handed;
    Focalized_xp5StockMenuAsk();
    return 0;
}

void Focalized_xp5HandoffRestore(void)
{
    int answer;
    if (!handoff_before.count) return;
    answer = FM_StockMenu_restoreMark(&handoff_before);
    if (answer == FM_STOCK_MENU_AIM_BUSY) {
        ++Focalized_xp5HandoffState.restore_busy;
        return;
    }
    ++*(answer == 1 ? &Focalized_xp5HandoffState.restored : &Focalized_xp5HandoffState.restore_refused);
    handoff_before.count = 0;
}
int Focalized_sessionShowStockOption(uint32_t row, uint32_t key) { (void)row; (void)key; return -1; }
void Focalized_sessionStockOpen(enum Focalized_DirectOpening opening) { (void)opening; }
void Focalized_sessionStockHandoff(const struct Focalized_MenuItem *item) { (void)item; }
int Focalized_sessionStockHandingOff(void) { return 0; }
void Focalized_sessionStockCancelHandoff(void) {}
enum Focalized_StockStatus Focalized_sessionStockBeginHandoff(void) { return FOCALIZED_STOCK_FAILED; }
enum Focalized_StockStatus Focalized_sessionStockReconcile(void) { return FOCALIZED_STOCK_RESUME; }
void Focalized_sessionStockRecoveryBegin(const struct Focalized_MenuItem *item, unsigned int tab_rail)
{
    (void)item;
    (void)tab_rail;
}
enum Focalized_StockStatus Focalized_sessionStockRecoveryStep(void) { return FOCALIZED_STOCK_RESUME; }
enum Focalized_StockStatus Focalized_sessionStockRestore(void) { return FOCALIZED_STOCK_RESUME; }
/* Nothing of stock's to close: its display is already the shooting one. */
enum Focalized_StockStatus Focalized_sessionStockClose(void) { return FOCALIZED_STOCK_RESUME; }
int Focalized_sessionStockFollowRoot(int start) { (void)start; return 0; }
int Focalized_sessionStockReturnOwnScreen(void) { return 0; }
/* Nothing of stock's moves under a close. */
unsigned int Focalized_sessionStockProgress(void) { return 0; }
int Focalized_sessionStockTransitionSound(const struct x70_menu_node *previous)
{
    (void)previous;
    return 0;
}

/* Explicit menu routes (a mod's link into the menu) and the Q app: absent. */
int Focalized_openMenuPending(void) { return 0; }
int Focalized_openMenuEvent(enum Focalized_SessionState session) { (void)session; return 0; }
int Focalized_directQOpen(void) { return FOCALIZED_DIRECT_REFUSED; }
enum Focalized_QBegin Focalized_qSessionBegin(void) { return FOCALIZED_Q_REFUSED; }
int Focalized_qSessionActive(void) { return 0; }
void Focalized_qSessionEnd(int accept) { (void)accept; }
