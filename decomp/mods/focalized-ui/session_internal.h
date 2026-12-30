#ifndef FOCALIZED_SESSION_INTERNAL_H
#define FOCALIZED_SESSION_INTERNAL_H

#include "x70mod.h"
#include "host_settings.h"
#include "session.h"
#include "session_platform.h"
#include "root.h"

#ifndef READ
#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))
#endif

extern enum Focalized_SessionState Focalized_sessionPhase;
extern int session_error;
/* Stock's side of the session's close. */
enum Focalized_CloseStock {
    /* The session closes stock's menu beneath the app once stock's keys are up. */
    FOCALIZED_CLOSE_STOCK,
    /* That close reached stock, which is closing its menu. */
    FOCALIZED_CLOSE_STOCK_SENT,
    /* Stock's controller owns its exit (Q, playback, a page stock opened, a
     * failure handed to stock, stock closing its own menu): only GL retires. */
    FOCALIZED_CLOSE_LEAVE_STOCK,
};
/* GL's frame through the close. */
enum Focalized_CloseFrame {
    FOCALIZED_CLOSE_RELEASE_FRAME,
    /* A close the app asked for (BACK at the root, a row that closed the
     * menu, the shutter) keeps GL's frame, and its claim on stock's menu
     * scenes, until stock's menu has closed: no stock menu frame shows on
     * the way out. */
    FOCALIZED_CLOSE_RETAIN_FRAME,
};
/* How the session closes (session.c): reset by Focalized_sessionGo as the
 * session opens and once it has closed, decided as the app opens over stock
 * and by whoever asks for the close, and carried out by CLOSING. */
struct Focalized_SessionClose {
    enum Focalized_CloseStock stock;
    enum Focalized_CloseFrame frame;
    /* CLOSING gives the display to stock once stock has made no progress
     * (Focalized_sessionStockProgress) for FOCALIZED_CLOSE_LIMIT_MS, and at
     * the latest by limit_ms. */
    unsigned int deadline_ms, limit_ms;
    unsigned int progress;
};
extern struct Focalized_SessionClose Focalized_sessionClose;
/* A close hands over through several stock steps in a row (a mode change,
 * stock's menu opening, its positioning with another mode change), each
 * bounded by its own wait of at most 3 s. The deadline restarts as each one
 * moves stock on: longer than any one stock wait inside CLOSING. */
enum { FOCALIZED_CLOSE_LIMIT_MS = 3500 };
/* However much stock moves, CLOSING ends by then. */
enum { FOCALIZED_CLOSE_TOTAL_LIMIT_MS = 15000 };
/* CLOSING's deadlines from `now`. */
void Focalized_sessionCloseStart(unsigned int now_ms);
/* Longer than GL's start, also after power-on or a failure. */
enum { FOCALIZED_OPEN_LIMIT_MS = 5000 };
/* The open app stands on stock's shooting or playback display, which stock
 * keeps: MENU opened it there and stock's menu stays closed. */
extern unsigned int stock_screen_session;

/* The session's transition (session.c): the machine's next phase for
 * `cause` (handover.h), its entry work, then the phase, then a frame step.
 * STAY changes nothing; an illegal cause is refused and reported. */
void Focalized_sessionGo(enum Focalized_HandoverCause cause);
/* The frame step's input work: requested closes. */
void Focalized_sessionInputDrain(void);
/* Key filter: close at the next frame step; with `preserve_stock`, leave
 * stock's menu to its own controller (the shutter closes it). */
void Focalized_sessionRequestClose(int preserve_stock);
/* Stock closes its own menu (S1, a row's or a hosted page's x70_menu_close). */
void Focalized_sessionFollowStockClose(void);
/* Key filter, while closed: MENU shows the warm app at once and opens it
 * over the menu stock opens for it. */
/* 1 when GL took the key (stock's long Q press); 0 lets stock have it. */
int Focalized_sessionOpenMenu(unsigned int key, unsigned int phase);
/* Key filter, while closing: MENU is kept, once, and opens the menu when the
 * close is done (Focalized_sessionClosedStep). 1 when Focal took the key. */
int Focalized_sessionKeepMenu(unsigned int key, unsigned int phase);
/* The close failed, or something else opened: the kept MENU goes nowhere. */
void Focalized_sessionDropKeptMenu(void);
/* Why a MENU entry was refused or dropped ("FUI key dropped"). */
enum {
    FOCALIZED_ENTRY_TEARING_DOWN = 1u << 0,
    FOCALIZED_ENTRY_STYLE = 1u << 1,
    FOCALIZED_ENTRY_GL = 1u << 2,
    FOCALIZED_ENTRY_DISPLAY_SHOWN = 1u << 3, /* GL shown without the shooting layer */
    FOCALIZED_ENTRY_MOUNT = 1u << 4,
};
/* The session closes with the menu's last frame still on the panel. */
void Focalized_sessionMenuLeftOnPanel(void);
/* Clear a runtime failure and schedule its hidden reopen. */
void Focalized_sessionRetryRuntime(void);
/* Observe stock's screen once per runtime step; retry on a later shooting entry. */
void Focalized_sessionStockScreenChanged(enum Focalized_StockScreen screen,
                                         int failure_latched_before_step);
/* MENU's opening: its key while it opens, until stock's menu has opened
 * underneath; 0 for an opening over stock's own context. */
unsigned int Focalized_sessionMenuEntry(void);
int Focalized_sessionOpeningQuickMenu(void);
/* Closing after MENU: stock's menu opens before it can close. WAITING
 * while it has not; then its cursor is the neutral one. */
enum Focalized_StockStatus Focalized_sessionStockMenuOpening(void);
/* Where a failure puts stock's cursor, or 0 to leave it. */
const struct Focalized_MenuItem *Focalized_sessionRecoverySelection(unsigned int *tab_rail);
/* The entry's request ends (OPEN or CLOSED). */
void Focalized_sessionEntryClear(void);
/* Closed: open over stock's context once stock is ready; with
 * `restored_root`, at stock's selection after restoring its root. */
int Focalized_sessionRequestStockEntry(int restored_root);
/* Open an explicit native selection over stock's current root. */
int Focalized_sessionRequestRoute(const struct Focalized_MenuItem *selection);
/* Closed over the shooting display: open the menu at `place` as MENU opens
 * it, with stock left on its own screen. */
int Focalized_sessionOpenAt(struct Focalized_AppOpening place, const struct x70_menu_node *root,
                            const struct Focalized_MenuItem *selection);
/* Key filter result: another filter or stock's own handling of the entry key. */
void Focalized_sessionEntryResult(unsigned int key, unsigned int phase, int consumed);
/* OPENING: stock took the entry key's press, so it takes the key's release. */
int Focalized_sessionEntryKeyIsStock(unsigned int key);
/* Stock has closed its menu: put back the neutral root's saved row. */
void Focalized_sessionStockRestoreSavedRow(void);
/* A row's command closed stock's menu: its row is the one MENU reopens on. */
void Focalized_sessionStockHoldSelection(void);
/* Whether a stock node is one of the menus the tree lists under its root. */
int Focalized_topLevelMenu(const struct x70_menu_node *node);
/* Whether a stock table lists `key` among its rows. */
int Focalized_stockTableHasKey(const struct x70_menu_node *node, uint32_t key);
/* Style switches (root.c): hand the menu to stock at the app's selection,
 * or open the app at stock's selection. */
void Focalized_sessionReleaseToStock(void);
void Focalized_sessionOpenStock(void);
/* A queued explicit menu route, advanced on the UI task. The session's
 * step hands it the phase: 1 when CLOSED or OPEN took the route for this
 * step; any other phase settles first. */
int Focalized_openMenuPending(void);
int Focalized_openMenuEvent(enum Focalized_SessionState session);

/* Each state's frame step (session.c's Focalized_sessionStep). */
void Focalized_sessionClosedStep(void);
enum FM_FocalStep Focalized_sessionOpeningStep(void);
enum FM_FocalStep Focalized_sessionPrepareFrame(void);
void Focalized_sessionHandoffStep(void);
void Focalized_sessionReturnStep(void);
void Focalized_sessionCloseStep(void);
/* The runtime asks the session what to declare, never for an app record. */
int Focalized_sessionOpenApp(enum Focalized_AppChoice app, struct Focalized_AppOpening request,
                             enum Focalized_AppStatus initial_status);
void Focalized_sessionComponent(Focal_LayerComponent *component, const void **props,
                                unsigned int *revision);
enum Focalized_AppStatus Focalized_sessionAppStatus(void);
const struct Focalized_MenuItem *Focalized_sessionSelection(unsigned int *tab_rail);
void Focalized_sessionAppExited(enum Focalized_AppExit exit, const struct Focalized_MenuItem *item);
int Focalized_sessionDecidingKey(void);
int Focalized_sessionRegistered(void);

#endif
