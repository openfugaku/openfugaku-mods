/* SPDX-License-Identifier: GPL-2.0-only
 *
 * X-Processor 4 one-touch movies, on the UI task (NOTES.md). The X-Pro3 has no movie key, but its
 * firmware still has the key's code: event 45, and an action for it in every state of live view. A
 * button that films sends that event. In stills standby the stock action gives up; here it asks for
 * the stock one-touch change to movie mode instead, which keeps the still settings. */
#include "fm_hook.h"
#include "fm_input.h"
#include "x70_menu.h"
#include "../include/fm_one_touch_movie.h"
#include "fm_one_touch_movie_xp4_phases.h"

enum { KEY_MOVIE_REC = 45, KEY_PRESSED = 0x100 };
enum { UI_LEVEL_SHOOTING = 3, UI_SCREEN_STANDBY = 4 };
enum { COMMAND_ONE_TOUCH_MOVIE = 0xbc, TO_STILLS = 0x83, TO_MOVIE = 0x84 };
enum { FN_BUTTON_TABLE = 27, FN_BUTTON_NONE = 23 };

/* Stock symbols (decomp/mods/targets/xpro3-200-xp4.json, symbol_evidence). */
extern volatile unsigned char ui_mode, menu_open, ui_deferred_command, input_record_mode;
extern volatile unsigned short ui_level, ui_shooting_command, ui_shooting_screen;
extern volatile unsigned int ui_posted_key_count;
extern char ui_event_poll_call[], ui_standby_movie_key_slot[], ui_standby_movie_key_stills[];
extern void ui_event_poll(void);
extern void ui_post_key(unsigned int code, unsigned int phase, unsigned int argument);
extern int ui_command_execute(unsigned int command, unsigned int a, unsigned int b,
                              unsigned int c, unsigned int d);
extern int ui_command_result(int result);
extern int ui_standby_movie_key(unsigned int a, unsigned int b);
extern unsigned int fn_key_button_id(unsigned int code);
extern unsigned int fn_conv_lookup(unsigned int table, unsigned int value, unsigned int a, unsigned int b);

static struct FM_OneTouchMovieXp4_State state;
static int (*button_films)(unsigned int fn_index);

static int movie_mode(void) { return input_record_mode == XP4_RECORD_MODE_MOVIE; }

static int change_mode(unsigned int direction)
{
    return ui_command_result(ui_command_execute(COMMAND_ONE_TOUCH_MOVIE, direction, 0, 0, 0));
}

static int films(unsigned int code)
{
    unsigned int id = fn_key_button_id(code);
    return id && id < FN_BUTTON_NONE && button_films(fn_conv_lookup(FN_BUTTON_TABLE, id, 0, 1));
}

static int key_filter(unsigned int code, unsigned int argument, unsigned int phase)
{
    int press = phase == FM_INPUT_KEY_PRESS;
    int owned = press && ui_mode == UI_LEVEL_SHOOTING && !menu_open && films(code);
    (void)argument;
    switch (FM_OneTouchMovieXp4_key(&state, code, press, phase == FM_INPUT_KEY_RELEASE, owned)) {
    case FM_ONE_TOUCH_MOVIE_XP4_KEY_MOVIE:
        /* The press alone: a redirect would send the button's repeats and release on as well. */
        ui_post_key(KEY_MOVIE_REC, KEY_PRESSED, 0);
        return 1;
    case FM_ONE_TOUCH_MOVIE_XP4_KEY_CONSUME: return 1;
    default: return 0;
    }
}

/* In place of the UI main loop's call of ui_event_poll. */
static void event_poll(void)
{
    ui_event_poll();
    if (state.phase == FM_ONE_TOUCH_MOVIE_XP4_IDLE || ui_posted_key_count || ui_deferred_command ||
        ui_shooting_command || ui_level != UI_LEVEL_SHOOTING ||
        ui_shooting_screen != UI_SCREEN_STANDBY)
        return;
    if (FM_OneTouchMovieXp4_standby(&state, movie_mode())) ui_post_key(KEY_MOVIE_REC, KEY_PRESSED, 0);
}
FM_HOOK_BL(ui_event_poll_call, event_poll, FM_PHASE_MAIN);

/* The stock action for the movie key in standby. */
static int standby_movie_key(unsigned int a, unsigned int b)
{
    if (FM_OneTouchMovieXp4_restores(&state)) return movie_mode() ? change_mode(TO_STILLS) : 0;
    return ui_standby_movie_key(a, b);
}
FM_HOOK_WORD(ui_standby_movie_key_slot, standby_movie_key, ui_standby_movie_key, FM_PHASE_MAIN);

__attribute__((used)) static int enter_movie(void)
{
    int result;
    if (ui_shooting_command) return 0;
    FM_OneTouchMovieXp4_enter(&state);
    result = change_mode(TO_MOVIE);
    if (result == -1) FM_OneTouchMovieXp4_enterRefused(&state);
    return result;
}
/* Where that action gives up in stills mode: mov r0, #0, then its return. */
FM_ARM32_THUNK static void stills_exit(void)
{
    __asm__("bl enter_movie\n pop {fp, pc}"); /* the stock action's own frame */
}
FM_HOOK_INSN(ui_standby_movie_key_stills, stills_exit, 0xe3a00000, FM_PHASE_MAIN);

int FM_OneTouchMovie_useButtons(int (*films_at)(unsigned int fn_index))
{
    if (!films_at) return -22;
    button_films = films_at;
    /* The newest filter gets a press first: before lib/menu's own, which would open the entry. */
    return FM_Input_keyFilterRegister(key_filter);
}
