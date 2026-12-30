/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include "fm_one_touch_movie_xp4_phases.h"

enum { FN1 = 0x21, FN2 = 0x203c };

static void movie_from_stills(void)
{
    struct FM_OneTouchMovieXp4_State b = {0};
    assert(FM_OneTouchMovieXp4_key(&b, FN1, 1, 0, 1) == FM_ONE_TOUCH_MOVIE_XP4_KEY_MOVIE);
    FM_OneTouchMovieXp4_enter(&b);
    assert(FM_OneTouchMovieXp4_key(&b, FN1, 0, 0, 0) == FM_ONE_TOUCH_MOVIE_XP4_KEY_CONSUME); /* repeat */
    assert(FM_OneTouchMovieXp4_key(&b, FN1, 0, 1, 0) == FM_ONE_TOUCH_MOVIE_XP4_KEY_CONSUME); /* release */
    assert(FM_OneTouchMovieXp4_key(&b, FN1, 0, 1, 0) == FM_ONE_TOUCH_MOVIE_XP4_KEY_PASS);
    assert(FM_OneTouchMovieXp4_standby(&b, 1) == 1);  /* movie standby: start */
    assert(FM_OneTouchMovieXp4_restores(&b) == 0);    /* stock starts the recording */
    assert(b.phase == FM_ONE_TOUCH_MOVIE_XP4_STARTED);
    assert(FM_OneTouchMovieXp4_standby(&b, 1) == 1);  /* recorded: ask for stills */
    assert(FM_OneTouchMovieXp4_restores(&b) == 1);
    assert(b.phase == FM_ONE_TOUCH_MOVIE_XP4_IDLE);
}

static void unused_keys_are_not_lost(void)
{
    struct FM_OneTouchMovieXp4_State b = {0};
    FM_OneTouchMovieXp4_enter(&b);
    assert(FM_OneTouchMovieXp4_standby(&b, 1) == 1);
    assert(FM_OneTouchMovieXp4_standby(&b, 1) == 0);  /* the start key was not used: give up */
    assert(FM_OneTouchMovieXp4_standby(&b, 1) == 1);  /* and return to stills */
    assert(FM_OneTouchMovieXp4_standby(&b, 1) == 0);
    assert(FM_OneTouchMovieXp4_standby(&b, 1) == 1);  /* posted again until stock takes it */
    assert(FM_OneTouchMovieXp4_restores(&b) == 1);
}

static void refused_or_left(void)
{
    struct FM_OneTouchMovieXp4_State b = {0};
    FM_OneTouchMovieXp4_enter(&b);
    FM_OneTouchMovieXp4_enterRefused(&b);
    assert(FM_OneTouchMovieXp4_standby(&b, 0) == 0 && b.phase == FM_ONE_TOUCH_MOVIE_XP4_IDLE);
    FM_OneTouchMovieXp4_enter(&b);
    FM_OneTouchMovieXp4_enterRefused(&b);
    assert(FM_OneTouchMovieXp4_standby(&b, 1) == 1 && FM_OneTouchMovieXp4_restores(&b) == 1);
    FM_OneTouchMovieXp4_enter(&b);
    assert(FM_OneTouchMovieXp4_standby(&b, 0) == 0 && b.phase == FM_ONE_TOUCH_MOVIE_XP4_IDLE);
}

static void movie_mode_is_left_alone(void)
{
    struct FM_OneTouchMovieXp4_State b = {0}; /* the DRIVE menu set movie mode, not this mod */
    assert(FM_OneTouchMovieXp4_key(&b, FN1, 1, 0, 1) == FM_ONE_TOUCH_MOVIE_XP4_KEY_MOVIE);
    assert(FM_OneTouchMovieXp4_restores(&b) == 0);
    assert(FM_OneTouchMovieXp4_standby(&b, 1) == 0 && b.phase == FM_ONE_TOUCH_MOVIE_XP4_IDLE);
}

static void other_buttons_keep_their_function(void)
{
    struct FM_OneTouchMovieXp4_State b = {0};
    assert(FM_OneTouchMovieXp4_key(&b, FN2, 1, 0, 0) == FM_ONE_TOUCH_MOVIE_XP4_KEY_PASS);
    assert(FM_OneTouchMovieXp4_key(&b, FN2, 0, 1, 0) == FM_ONE_TOUCH_MOVIE_XP4_KEY_PASS);
    assert(FM_OneTouchMovieXp4_key(&b, FN1, 1, 0, 1) == FM_ONE_TOUCH_MOVIE_XP4_KEY_MOVIE);
    assert(FM_OneTouchMovieXp4_key(&b, FN2, 0, 1, 0) == FM_ONE_TOUCH_MOVIE_XP4_KEY_PASS);
    /* A press after a lost release, now in a menu. */
    assert(FM_OneTouchMovieXp4_key(&b, FN1, 1, 0, 0) == FM_ONE_TOUCH_MOVIE_XP4_KEY_PASS);
    assert(FM_OneTouchMovieXp4_key(&b, FN1, 0, 1, 0) == FM_ONE_TOUCH_MOVIE_XP4_KEY_PASS);
}

int main(void)
{
    movie_from_stills();
    unused_keys_are_not_lost();
    refused_or_left();
    movie_mode_is_left_alone();
    other_buttons_keep_their_function();
    return 0;
}
