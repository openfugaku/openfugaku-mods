#ifndef FM_SHOOTING_REQUESTS_H
#define FM_SHOOTING_REQUESTS_H

#include "fm_event.h"

/* The half-press and the shooting display's unfinished work, for a feature
 * that takes over the shutter button. A token names one request to the
 * camera from its start to its completion; its upper half is the kind. */

/* Everything below but FM_ShootingRequests_post runs on the UI task. */
enum FM_ShootingState {
    FM_ShootingState_HALF_PRESS = 1u << 0,   /* request kind 0x20b unfinished */
    FM_ShootingState_HALF_RELEASE = 1u << 1, /* 0x20c */
    FM_ShootingState_SETTINGS = 1u << 2,     /* 0x20d */
    FM_ShootingState_FRAME = 1u << 3,        /* 0x20e */
    FM_ShootingState_CAPTURE = 1u << 4,      /* 0x20f */
    FM_ShootingState_CHANGING = 1u << 5,     /* the display is changing pages */
    FM_ShootingState_MENU = 1u << 6,         /* a stock menu or picker is open */
    FM_ShootingState_NOT_SHOOTING = 1u << 7, /* playback, set-up or another mode */
    FM_ShootingState_PLAYBACK = 1u << 8,
    FM_ShootingState_MOVIE = 1u << 9,        /* the movie program is selected */
    FM_ShootingState_DRIVE = 1u << 10,       /* stock's DRIVE screen is shown */
    FM_ShootingState_MOD_MENU = 1u << 11,    /* a mod's own menu is drawn; stock's cursor stays inactive */
};
unsigned int FM_ShootingRequests_state(void);
/* What a parameter change or a replayed key has to wait for. */
#define FM_SHOOTING_BUSY (FM_ShootingState_HALF_PRESS | FM_ShootingState_HALF_RELEASE | \
    FM_ShootingState_SETTINGS | FM_ShootingState_CHANGING | FM_ShootingState_MENU | FM_ShootingState_NOT_SHOOTING)

/* 0 when half-presses are reported. */
int FM_ShootingRequests_ready(void);
/* Run work on the UI task; nonzero when it was not taken. */
int FM_ShootingRequests_post(void (*work)(void));
/* Call work every ms, or once after ms, on the camera's timer task. */
struct FM_ShootingTimer { unsigned int handle; int hold; volatile unsigned int running; };
int FM_ShootingRequests_repeat(struct FM_ShootingTimer *timer, unsigned int ms, void (*work)(void));
int FM_ShootingRequests_after(struct FM_ShootingTimer *timer, unsigned int ms, void (*work)(void));
void FM_ShootingRequests_stop(struct FM_ShootingTimer *timer);
/* Keep the mods loaded while busy answers nonzero (lib/lifetime). The handle,
 * or negative when unloading has begun. */
int FM_ShootingRequests_hold(int (*busy)(void *unused));
void FM_ShootingRequests_unhold(int handle);
/* Hand stock a key event (fm_input.h: code | phase). It passes the key
 * filters like a pressed key's. */
int FM_ShootingRequests_send(unsigned int event);
/* Close the open stock menu, as BACK does. */
void FM_ShootingRequests_closeMenu(void);
/* Draw the shooting display again from the current settings. */
void FM_ShootingRequests_redraw(void);

/* Stock is about to act on a half-press, a replayed one included. */
FM_NOTICE_EVENT(FM_HalfPressStarting, FM_EVENT_TASK, "UI task", 0, 0);
/* Stock is about to act on its release. Set *keep to hold the half-press. */
struct FM_HalfPressReleasing { int *keep; };
FM_EVENT(FM_HalfPressReleasing, FM_EVENT_TASK, "UI task", 0, 0);
struct FM_HalfPressReleased { int status; };
FM_EVENT(FM_HalfPressReleased, FM_EVENT_TASK, "UI task", 0, 0);
/* The half-press request the camera was given, and its completion. */
struct FM_HalfPressRequested { unsigned int token; int status; };
FM_EVENT(FM_HalfPressRequested, FM_EVENT_TASK, "UI task", 0, 0);
struct FM_HalfPressCompleted { unsigned int token; };
FM_EVENT(FM_HalfPressCompleted, FM_EVENT_TASK, "UI task", 0, 0);

#endif
