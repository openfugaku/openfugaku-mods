#ifndef FOCALIZED_SESSION_PLATFORM_H
#define FOCALIZED_SESSION_PLATFORM_H

#include "stock_screen.h"

#include "input_profile.h"
#include "menu_model.h"
#include "app.h"
#include "direct_actions.h"

/* What a step that follows stock reports to the session. */
enum Focalized_StockStatus {
    FOCALIZED_STOCK_WAITING,
    FOCALIZED_STOCK_RESUME,
    FOCALIZED_STOCK_CLOSED,
    FOCALIZED_STOCK_FAILED,
    FOCALIZED_STOCK_ROOT_READY,
};

unsigned int Focalized_sessionPlatformObserverStackBytes(void);
/* Stock's frame replaced GL's last image on the panel. */
int Focalized_sessionPlatformStockShown(void);
/* focalized_main.c: 1 from FM_BootScreenOn until the session registers,
 * while stock applies its startup settings. */
int Focalized_startingUp(void);
int Focalized_sessionPlatformObserve(void *stack);
/* FM_BootScreenOn, after the runtime registers: follow stock's shooting
 * display from its first frame, and keep stock's OSD and focus frame off the
 * panel until the app's first frame, a failure or the platform limit. */
void Focalized_sessionPlatformBoot(void);
/* Task context, from the key filter when MENU takes the GL layer: withhold stock
 * OSD publications until the layer's first output, close, or the platform limit. */
void Focalized_sessionPlatformWithholdStockOutput(void);
/* UI task: the menu covers stock's shooting display, or no longer does. While
 * covered, stock's live view runs in the reduced mode of stock's own menu. */
void Focalized_sessionPlatformCoverLiveView(int covered);

/* Key filter: stock's menu driver is sending this key itself; it stays
 * stock's. */
int Focalized_sessionPlatformDriverKey(unsigned int key, int release);
/* Stock is closing its own menu (a row's close, the shutter): its keys are
 * stock's. */
int Focalized_sessionPlatformStockMenuClosing(void);
/* While the app covers stock's shooting display: stock's focus and face
 * marks, which stock draws outside its display frame, stay off the panel. */
void Focalized_sessionPlatformWithholdStockMarks(int withheld);
/* While the app covers stock's shooting display: stock's own render is
 * withheld (1) or runs again (0). */
void Focalized_sessionPlatformWithholdRender(int withheld);
/* Stock rendered a frame although its render was withheld under the app. */
int Focalized_sessionPlatformStockRenderSkipped(void);
/* The session no longer draws stock's menu scenes: stock draws again a menu
 * it left open whose last render the session's claim kept empty. */
void Focalized_sessionPlatformMenuSceneReleased(void);
/* Size the app's display for the output stock shows now: >0 while it is
 * changing, 0 when it fits, <0 on failure. */
int Focalized_sessionPlatformMatchOutput(void);
/* A stock foreground painter (another mod's full-screen stock scene) is
 * visible over stock's display. */
int Focalized_sessionPlatformStockForeground(void);
/* Reserve stock's shooting display for Focal's overlays while `hides`
 * answers 1. 0, or nonzero when the body refuses. */
int Focalized_sessionPlatformReserveStockDisplay(int (*hides)(void));
/* Stock's MENU STYLE value as the body stores it, for the event log. */
unsigned int Focalized_sessionPlatformStyleWord(void);
/* The stack the body's stock observer runs on, filled by the session before
 * Focalized_sessionPlatformObserve gets it; null for a body whose observers
 * run on stock's own stacks. 0, or a session error. */
int Focalized_sessionPlatformObserverStack(unsigned char **stack);

int Focalized_sessionStockActive(void);
/* Stock is on its own shooting or playback display, or the Focalized
 * session owns a cursor-free Shooting/SET-UP transition. */
int Focalized_sessionStockOnOwnScreen(void);
/* Stock has settled on its own scene: the shooting or playback display, with
 * no menu page beneath it. Stock's record state can report the shooting
 * display a moment before its scene leaves the menu, and pixels painted in
 * that gap are the menu's. */
int Focalized_sessionStockSettledOnOwnScreen(void);
/* The open app's stock context is gone: stock left its menu, or, for an app
 * on stock's own screen, left that screen for another of its own. */
int Focalized_sessionStockLeft(void);
void Focalized_sessionStockSaveSelection(void);
int Focalized_sessionStockReplaying(void);
int Focalized_sessionStockActivationPending(void);
enum Focalized_InputFocus Focalized_sessionStockFocus(void);
int Focalized_sessionStockClaims(unsigned int scene);
/* Where the menu opens after MENU: the root MENU opens and stock's saved
 * row of it. 0, or a session error. */
int Focalized_sessionStockPrimePlace(struct Focalized_AppOpening *place);
/* Stock's cursor node; the root MENU opens; what it would open, as one word. */
const struct x70_menu_node *Focalized_sessionStockNode(void);
const struct x70_menu_node *Focalized_sessionStockOpeningRoot(void);
unsigned int Focalized_sessionStockStartKey(void);
/* Stock's menu node and row become the neutral cursor; their place in the
 * menu tree. 0 or FOCALIZED_SESSION_ERROR_SELECTED_ITEM_UNMAPPED. */
int Focalized_sessionStockLocate(struct Focalized_AppOpening *place);
/* The menu's focus is on `row` of the menu tree, on the option `option` of its
 * picker, or on the rail. When it is one of stock's rows, it becomes the
 * session's selection, which stock's cursor follows. */
void Focalized_sessionStockSelect(uint32_t row, uint32_t option, int rail);
/* Stock draws the screen of `row` of the menu tree itself: uncover stock's
 * display and have stock open the row. 0 when it is not one of stock's
 * rows. */
int Focalized_sessionShowStockScreen(uint32_t row);
/* Stock's menu is open, or opening, for such a row. */
int Focalized_sessionUsesStockMenu(void);
/* Stock draws the screen option `key` of `row` opens itself (CUSTOM WHITE
 * BALANCE measured on the shutter): uncover stock's display and have stock
 * open that option. 0 when the row's options do not include it. */
int Focalized_sessionShowStockOption(uint32_t row, uint32_t key);
/* Where the menu opens over stock's open menu; no root over stock's Q. */
int Focalized_sessionStockOpenPlace(struct Focalized_AppOpening *place);
void Focalized_sessionStockHandoff(const struct Focalized_MenuItem *item);
/* The switch to stock has begun (its positioning, key or stock's screen). */
int Focalized_sessionStockHandingOff(void);
void Focalized_sessionStockCancelHandoff(void);
void Focalized_sessionStockRecoveryBegin(const struct Focalized_MenuItem *item, unsigned int tab_rail);
const struct Focalized_MenuItem *Focalized_sessionStockCaptureSelection(unsigned int *tab_rail);
/* Recover the selected row through native navigation. */
enum Focalized_StockStatus Focalized_sessionStockRecoveryStep(void);
/* Restore the native root after a handoff. */
enum Focalized_StockStatus Focalized_sessionStockRestore(void);
enum Focalized_StockStatus Focalized_sessionStockClose(void);
/* A row's activation: switch to the screen stock opens by request
 * (Focalized_directOpen) once GL and stock's menu have closed. The app closes;
 * the session hands off with GL's last frame (Focalized_sessionStockReconcile). */
void Focalized_sessionStockOpen(enum Focalized_DirectOpening opening);
void Focalized_sessionStockKeepSelection(void);
/* Stock's mode follows the root of the app's selection: SET-UP or SHOOTING.
 * `start` begins a switch the selection asks for; without it the call only
 * advances one in flight. 1 while a switch is in flight. */
int Focalized_sessionStockFollowRoot(int start);
/* A Focalized session in native SET-UP returns to the shooting display on exit. */
int Focalized_sessionStockReturnOwnScreen(void);
/* Changes whenever stock's side of a handover moves on: its mode, screen,
 * page or root, or the step the session is waiting on. Compared only for
 * equality. */
unsigned int Focalized_sessionStockProgress(void);
/* The app's selected Shooting, Set-Up or Playback root, or 0. Its native
 * operation click provides feedback when a directional key changes the
 * stock mode. */
const struct x70_menu_node *Focalized_sessionStockSelectionRoot(void);
int Focalized_sessionStockTransitionSound(const struct x70_menu_node *previous);
/* Position stock at the row and open it, or RESUME when stock cannot reach
 * it; then follow stock until it returns (RESUME) or leaves its menu (CLOSED).
 * A requested opening is CLOSED once stock's screen shows or stock declines,
 * and FAILED when stock accepts and never shows it. */
enum Focalized_StockStatus Focalized_sessionStockBeginHandoff(void);
enum Focalized_StockStatus Focalized_sessionStockReconcile(void);

#endif
