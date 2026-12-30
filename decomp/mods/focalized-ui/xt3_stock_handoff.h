/* The X-T3 hand-off of a row Focal does not draw to stock's own menu (xt3_stock_handoff.c). UI task
 * only. */
#ifndef XT3_STOCK_HANDOFF_H
#define XT3_STOCK_HANDOFF_H

#include "focal_xt3_menu_model.h"

/* Opens stock's menu and walks it to the route's row, ending with stock's OK on it. The Focal page
 * is closed first. */
void Focalized_xt3StockHandoffStart(const struct Focalized_Xt3StockRoute *route);
/* For each press the key filter sees while the Focal page is shut: 1 when it is the hand-off's
 * own key, which goes to stock; for a camera key 0, and the hand-off types nothing more. Other events
 * answer 0. */
int Focalized_xt3StockHandoffPress(unsigned int key);
/* For each key release routed: chooses the hand-off's next key, or looks whether the row's own stock
 * screen has been left. */
void Focalized_xt3StockHandoffReleased(unsigned int key);
/* After a start: `returned` is called once when the person leaves the row's stock screen with stock's
 * menu closed again (the hand-off closes its list), not when they leave for shooting or playback. Only on
 * a body whose target asks for it (FOCAL_XT3_HANDOFF_RETURNS). */
void Focalized_xt3StockHandoffReturns(void (*returned)(void));
/* A Focal page opens: nothing is to return any more. */
void Focalized_xt3StockHandoffForget(void);
/* The root's part when a walk gave up short of its row (stock did not take the keys in time, the key
 * limit), on the UI task: 1 when the Focal page is open, opened again on the row the walk left unless a key
 * of the camera's had opened it. */
int Focalized_xt3StockHandoffGaveUp(void);
/* The camera leaves for a mode that is not on a walk's way: a running walk and a way back end, with their loading
 * spinner. */
void Focalized_xt3StockHandoffStop(void);
/* 1 while stock's FOCUS AREA screen takes the camera's keys: a shooting screen without stock's menu, whose MENU/OK stock
 * needs to leave it. Always 0 on a body whose UI machine states are not located. */
int Focalized_xt3StockFocusArea(void);
/* 1 while that or another screen of stock's over the live image has MENU/OK for its own: EVF and LCD COLOR ADJUSTMENT
 * store with it and go back to SET UP. The Focal page does not open there. */
int Focalized_xt3StockNeedsOk(void);

/* 1: DISP/BACK out of a row's stock screen leads back to the Focal page by stock's UI state words
 * (xt3_stock_way_back.h), on the bodies whose target names them. */
#if !defined(FOCAL_XP4_STOCK_UI_MACHINES) || FOCAL_XP4_STOCK_UI_MACHINES
#define FOCALIZED_XT3_WAY_BACK 1
/* Asked for each key event while the page is shut, before the page looks at it. `keep`: a key that only moves in menus,
 * not the shutter's or PLAY. 1: the key is taken, stock's menu is closing and the page opens next. */
int Focalized_xt3StockWayBackKey(unsigned int key, unsigned int phase, int keep);
/* The page that was opened for the end of a hand-over or of a way back has no picture yet, which takes up to a second
 * after stock's menu. A key would act on it unseen: a second DISP/BACK closed it. 0 after 4 s in any case. */
int Focalized_xt3StockPageUnseen(void);
/* The root's: the menu opens as for a MENU/OK press on the shooting screen, not on the row it was left on. 1 when a
 * Focal page is open. */
int Focalized_xt3StockHandoffOpenMenu(void);
#else
#define FOCALIZED_XT3_WAY_BACK 0
static inline int Focalized_xt3StockWayBackKey(unsigned int key, unsigned int phase, int keep)
{ (void)key; (void)phase; (void)keep; return 0; }
static inline int Focalized_xt3StockPageUnseen(void) { return 0; }
#endif
/* 1 while a request stock's UI task sent has no answer yet; always 0 on a body whose request words are not located. */
int Focalized_xt3StockRequestOpen(void);

#endif
