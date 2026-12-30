#ifndef FOCALIZED_INPUT_PROFILE_H
#define FOCALIZED_INPUT_PROFILE_H

struct Focal_Event;
struct Focal_ListPaging;

/* The app's keys the toolkit does not interpret (FOCAL_KEY's `key`). */
enum Focalized_Key {
    FOCALIZED_KEY_CAPTURE = 1, /* the shutter's half-press */
    FOCALIZED_KEY_PLAYBACK,
    FOCALIZED_KEY_QUICK_MENU,  /* Q */
    FOCALIZED_KEY_MENU_STYLE,  /* the side Fn: the other menu style */
    FOCALIZED_KEY_QUICK_MENU_RELEASE,
    FOCALIZED_KEY_DELETE,      /* the delete (trash) button */
    FOCALIZED_KEY_TOP_FN,
    FOCALIZED_KEY_AE_LOCK,     /* the AE-L button */
    FOCALIZED_KEY_AF_LOCK,     /* the AF-L button */
    FOCALIZED_KEY_FN1,         /* the Fn button beside the lens mount */
    FOCALIZED_KEY_AF_AE_LOCK,  /* the combined AF/AE-L button */
    FOCALIZED_KEY_POWER_OFF,
    /* A command dial that shows the menu's next or previous screen of rows,
     * on into the next tab, as a body's stock menu does (the X-E5's front
     * dial; Focalized_frontDialScreens). */
    FOCALIZED_KEY_SCREEN_NEXT,
    FOCALIZED_KEY_SCREEN_PREVIOUS,
    /* A command dial that steps tabs in place at the menu root (keeping row
     * or rail focus), honoring a coalesced magnitude in event->amount. */
    FOCALIZED_KEY_TAB_NEXT,
    FOCALIZED_KEY_TAB_PREVIOUS,
};

enum Focalized_InputFocus {
    FOCALIZED_INPUT_SHOOTING,      /* the shooting display: MENU/OK opens the menu */
    FOCALIZED_INPUT_STOCK_SCREEN,  /* another stock screen (Q, its edit flow, ...) */
    FOCALIZED_INPUT_TAB_RAIL,
    FOCALIZED_INPUT_MENU_CONTENT,
    FOCALIZED_INPUT_PLAYBACK,      /* playback display: MENU/OK opens its menu */
};

extern const unsigned int Focalized_inputQEditHoldMs;
/* The toolkit event for a physical key: the d-pad (pressed or repeating), OK,
 * DISP/BACK and the command dial as directions, activate, back and adjust;
 * the shutter, PLAYBACK, Q, delete and side Fn presses as their enum Focalized_Key. 1 with
 * `out` filled (time_ms zero), 0 for every other key and phase. */
int Focalized_inputEvent(unsigned int key, unsigned int phase, struct Focal_Event *out);
/* The app key a press is, or 0. */
unsigned int Focalized_inputKey(unsigned int key, unsigned int phase);
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
/* MY MENU's keys on a body whose X100VI look has MY MENU (AE-L and AF-L pin a row, DELETE removes
 * one): the app key a press is, or 0. The body's event numbers live in the source its firmware
 * selects (input_my_menu_xt3_511.c, or input_my_menu_none.c for a body without MY MENU). */
unsigned int Focalized_inputMyMenuKey(unsigned int key, unsigned int phase);
#endif
/* 1 for the focus stick pushed diagonally. Each diagonal is a key of its own, numbered between the two directions beside
 * it, and no page binds one. */
int Focalized_inputStickDiagonal(unsigned int key);
#if defined(XP4_TARGET) || !defined(__arm__)
/* 1 for a key that only moves in a menu: the arrows, the focus stick in all eight directions, the dials, MENU/OK, DISP/BACK
 * and Q. 0 for the shutter, for PLAY and for a key no page knows: those are stock's at any time. */
int Focalized_inputOnlyMoves(unsigned int key, unsigned int phase);
#endif
int Focalized_inputIsPress(unsigned int phase);
int Focalized_inputIsRelease(unsigned int phase);
/* Only physical keys with a matching release may hold up a handoff. */
int Focalized_inputHasRelease(unsigned int key);
int Focalized_inputEntersQ(unsigned int key, unsigned int phase, enum Focalized_InputFocus focus);
/* Stock's long Q press from the shooting display: the UI event its timer 17
 * sends 1.5 s after a Q press, which opens stock's own Q editor. GL takes it
 * and opens stock's Q plus its assignment page instead. */
int Focalized_inputIsQHold(unsigned int key, unsigned int phase, enum Focalized_InputFocus focus);
/* The held physical key an event continues (Q for stock's long Q press), or
 * a value no key has. */
unsigned int Focalized_inputContinuedKey(unsigned int key);
/* The half-press a full press of the shutter completes, or a value no key
 * has. An open app that took the half-press keeps the full press too. */
unsigned int Focalized_inputHalfPress(unsigned int key);
/* 1 while the Q key is still down: a long press opened Q before its app, so
 * the app starts at the assignment page the hold asks for. */
int Focalized_inputQHeld(void);
/* How the menu's lists page: whole pages, as stock's do on bodies without a
 * touchscreen; with one, 0: they scroll and paging is not linked. */
const struct Focal_ListPaging *Focalized_inputListPaging(void);
/* MENU/OK opens the menu as stock opens it: over playback on its press; over
 * the shooting display on its release while stock's hold still runs, so a
 * longer hold reaches stock (it locks the controls). */
int Focalized_inputEntersMenu(unsigned int key, unsigned int phase,
                             enum Focalized_InputFocus focus);
/* The press of a key whose release may open the menu: the menu mounts and
 * lays out while the key is down. */
int Focalized_inputPreparesMenu(unsigned int key, unsigned int phase,
                                enum Focalized_InputFocus focus);
/* The menu took the release that opens it: end stock's hold, as stock's own
 * release does before its menu opens. */
void Focalized_inputEndMenuHold(void);
/* A key an open app keeps from stock, whatever stock shows beneath it:
 * every button but those whose press leaves the app for stock (the power
 * switch, the shutter, PLAYBACK, Q). The eye sensor, VIEW MODE and stock's
 * operation notifications stay stock's (open_keys.c). */
int Focalized_inputKeptFromStockScreen(unsigned int key);
/* An open app's answer for a key nothing in it took: 1 for a taken key or
 * one it keeps from stock, dropped and counted; 0 for stock's own. A key
 * left to stock moved stock's menu beneath the app. */
int Focalized_inputOpenAppKey(unsigned int key, unsigned int phase, int taken);
/* A key no one gets: counted and logged as "FUI key dropped". */
void Focalized_inputDropKey(unsigned int key);
extern unsigned int Focalized_inputKeysDropped;

/* The body can cancel a live picker before passing a native control to stock. */
extern int Focalized_xt20InputLeavesLivePicker(unsigned int key, unsigned int phase)
    __attribute__((weak));
#endif

