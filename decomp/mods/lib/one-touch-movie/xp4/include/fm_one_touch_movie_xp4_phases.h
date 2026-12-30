/* SPDX-License-Identifier: GPL-2.0-only
 *
 * The phases of a one-touch movie, without anything of the camera in them. */
#pragma once

enum FM_OneTouchMovieXp4_Phase {
    FM_ONE_TOUCH_MOVIE_XP4_IDLE,
    FM_ONE_TOUCH_MOVIE_XP4_ENTERING,       /* the change to movie mode was requested */
    FM_ONE_TOUCH_MOVIE_XP4_START_POSTED,   /* in movie standby; the movie key was posted */
    FM_ONE_TOUCH_MOVIE_XP4_STARTED,        /* stock has the key: recording, or refused */
    FM_ONE_TOUCH_MOVIE_XP4_RESTORE_POSTED, /* standby again; the key that asks for stills was posted */
};

enum FM_OneTouchMovieXp4_Key {
    FM_ONE_TOUCH_MOVIE_XP4_KEY_PASS,    /* the button keeps its own function */
    FM_ONE_TOUCH_MOVIE_XP4_KEY_CONSUME,
    FM_ONE_TOUCH_MOVIE_XP4_KEY_MOVIE,   /* the press becomes the stock movie key */
};

struct FM_OneTouchMovieXp4_State {
    unsigned int held; /* the button whose press became the movie key, 0 for none */
    unsigned char phase;
};

/* A button event. owned: the button films, and the camera shows live view with no menu. */
enum FM_OneTouchMovieXp4_Key FM_OneTouchMovieXp4_key(struct FM_OneTouchMovieXp4_State *state,
                                                     unsigned int code, int press, int release, int owned);
/* The movie key reached stills standby. Call enterRefused when the change did not start. */
void FM_OneTouchMovieXp4_enter(struct FM_OneTouchMovieXp4_State *state);
void FM_OneTouchMovieXp4_enterRefused(struct FM_OneTouchMovieXp4_State *state);
/* The UI is in standby with nothing pending. Returns 1 when the movie key has to be posted. */
int FM_OneTouchMovieXp4_standby(struct FM_OneTouchMovieXp4_State *state, int movie_mode);
/* The movie key reached movie standby. Returns 1 when it asks for the still settings. */
int FM_OneTouchMovieXp4_restores(struct FM_OneTouchMovieXp4_State *state);
