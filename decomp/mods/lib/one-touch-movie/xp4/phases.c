/* SPDX-License-Identifier: GPL-2.0-only
 *
 * The phases of a one-touch movie (NOTES.md). */
#include "fm_one_touch_movie_xp4_phases.h"

enum FM_OneTouchMovieXp4_Key FM_OneTouchMovieXp4_key(struct FM_OneTouchMovieXp4_State *state,
                                                     unsigned int code, int press, int release, int owned)
{
    if (!press) {
        /* The movie key acts on its press. Stock never sees the rest of this one. */
        if (!state->held || code != state->held) return FM_ONE_TOUCH_MOVIE_XP4_KEY_PASS;
        if (release) state->held = 0;
        return FM_ONE_TOUCH_MOVIE_XP4_KEY_CONSUME;
    }
    if (code == state->held) state->held = 0;
    if (!owned) return FM_ONE_TOUCH_MOVIE_XP4_KEY_PASS;
    state->held = code;
    return FM_ONE_TOUCH_MOVIE_XP4_KEY_MOVIE;
}

void FM_OneTouchMovieXp4_enter(struct FM_OneTouchMovieXp4_State *state)
{
    state->phase = FM_ONE_TOUCH_MOVIE_XP4_ENTERING;
}

/* The next standby then asks for stills again, or goes idle if the mode never changed. */
void FM_OneTouchMovieXp4_enterRefused(struct FM_OneTouchMovieXp4_State *state)
{
    state->phase = FM_ONE_TOUCH_MOVIE_XP4_STARTED;
}

int FM_OneTouchMovieXp4_standby(struct FM_OneTouchMovieXp4_State *state, int movie_mode)
{
    switch (movie_mode ? state->phase : FM_ONE_TOUCH_MOVIE_XP4_IDLE) {
    case FM_ONE_TOUCH_MOVIE_XP4_ENTERING:
        state->phase = FM_ONE_TOUCH_MOVIE_XP4_START_POSTED;
        return 1;
    case FM_ONE_TOUCH_MOVIE_XP4_START_POSTED:
        /* Stock did not use the key. */
        state->phase = FM_ONE_TOUCH_MOVIE_XP4_STARTED;
        return 0;
    case FM_ONE_TOUCH_MOVIE_XP4_STARTED:
        state->phase = FM_ONE_TOUCH_MOVIE_XP4_RESTORE_POSTED;
        return 1;
    case FM_ONE_TOUCH_MOVIE_XP4_RESTORE_POSTED:
        /* Stock did not use the key: post it again next time. */
        state->phase = FM_ONE_TOUCH_MOVIE_XP4_STARTED;
        return 0;
    default:
        state->phase = FM_ONE_TOUCH_MOVIE_XP4_IDLE;
        return 0;
    }
}

int FM_OneTouchMovieXp4_restores(struct FM_OneTouchMovieXp4_State *state)
{
    if (state->phase == FM_ONE_TOUCH_MOVIE_XP4_RESTORE_POSTED) {
        state->phase = FM_ONE_TOUCH_MOVIE_XP4_IDLE;
        return 1;
    }
    if (state->phase == FM_ONE_TOUCH_MOVIE_XP4_ENTERING ||
        state->phase == FM_ONE_TOUCH_MOVIE_XP4_START_POSTED)
        state->phase = FM_ONE_TOUCH_MOVIE_XP4_STARTED;
    return 0;
}
