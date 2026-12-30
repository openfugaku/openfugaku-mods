#ifndef FOCALIZED_SESSION_H
#define FOCALIZED_SESSION_H

/* Keep the current view while it owns a native Playback operation. The
 * caller releases the hold after Playback returns to the shooting display. */
void Focalized_sessionHoldNativePlayback(int held);
int Focalized_sessionNativePlaybackHeld(void);

/* The menu apps' session with stock (session*.c): stock's menu beneath the
 * app, Q, and handoffs to stock screens. lib/menu-driver positions stock's
 * menu and switches its roots; actions complete by stock routine calls
 * (direct_actions.h). */

#include "app.h"
#include "handover.h"
#include "fm_focal_host.h"

enum Focalized_SessionError {
    FOCALIZED_SESSION_ERROR_INVALID_CONFIG = -200,
    FOCALIZED_SESSION_ERROR_STACK_ALLOC = -201,
    FOCALIZED_SESSION_ERROR_OVERLAY_REGISTER = -202,
    FOCALIZED_SESSION_ERROR_MENU_TAKEOVER_REGISTER = -203,
    FOCALIZED_SESSION_ERROR_MENU_BUILD = -204,
    FOCALIZED_SESSION_ERROR_SELECTED_ITEM_UNMAPPED = -205,
    FOCALIZED_SESSION_ERROR_PLUGIN_UNAVAILABLE = -206,
    FOCALIZED_SESSION_ERROR_VIEW_OPEN = -207,
    FOCALIZED_SESSION_ERROR_KEY_FILTER_REGISTER = -208,
    FOCALIZED_SESSION_ERROR_COMMIT_REGISTER = -210,
    FOCALIZED_SESSION_ERROR_FRAME_REGISTER = -214,
    FOCALIZED_SESSION_ERROR_STOCK_SCREEN_MISSING = -211,
    FOCALIZED_SESSION_ERROR_STOCK_RESTORE = -212,
    FOCALIZED_SESSION_ERROR_STOCK_HANDOFF = -213,
    /* CLOSING outlived its deadline: the display went to stock. */
    FOCALIZED_SESSION_ERROR_CLOSE_TIMEOUT = -215,
    /* Stock presented a frame while an open session owned the screen. */
    FOCALIZED_SESSION_ERROR_STOCK_UNDER_SESSION = -216,
    /* OPENING outlived its deadline: the app never showed. */
    FOCALIZED_SESSION_ERROR_OPEN_TIMEOUT = -217,
    /* A handover the state machine does not allow (handover.h). */
    FOCALIZED_SESSION_ERROR_HANDOVER = -218,
};

/* The session's one state machine (handover.h): Focalized_sessionGo is its
 * only transition, and every cause it is given is checked there. A cause the
 * machine does not allow is a failure: it asserts in host builds, and on the
 * camera it is counted (Focalized_handoverIllegalCount), logged as
 * "FUI handover illegal" (phase | cause << 8) and fails the runtime with
 * FOCALIZED_SESSION_ERROR_HANDOVER, whose recovery closes the session. */
extern unsigned int Focalized_handoverIllegalCount;
/* Focalized_handoverStatusWord of the current phase, last cause and owners. */
extern volatile unsigned int Focalized_handoverStatus;

/* UI task, once before MENU (stock's key observer must run after the host's filter). */
int Focalized_sessionRegister(void);
void Focalized_sessionRedraw(void);
enum Focalized_SessionState Focalized_SessionState(void);
/* The app owns the display and its keys: open, or opening after MENU. */
int Focalized_sessionAppOpen(void);
/* The list menu owns input and can present a text keyboard. */
int Focalized_sessionMenuOpen(void);
int Focalized_sessionShown(void);
/* Read-only draw policy once the app owns the menu. */
int Focalized_sessionClaims(unsigned int scene);

/* The root's host callbacks (runtime_app.c). */
enum FM_FocalStep Focalized_sessionStep(void);
int Focalized_sessionStop(void);
void Focalized_sessionRecover(int error);
/* The list app's warm declaration (runtime_app.c): kept mounted while closed in
 * the FUJIMOD style on the shooting display, at the root MENU opens and its
 * saved row. */
int Focalized_sessionKeepsWarm(void);
/* A mounted warm app stays until the session leaves the FUJIMOD style or
 * fails. */
int Focalized_sessionWarmStays(void);
/* 1 from a close until the next owner's first frame, stock's or the shooting
 * layer's: the panel still shows the menu's last frame. */
int Focalized_sessionMenuOnPanel(void);
void Focalized_sessionObserveWarm(void);
void Focalized_sessionRetireWarm(void);
int Focalized_sessionMount(void);
int Focalized_sessionMounted(void);

#endif
