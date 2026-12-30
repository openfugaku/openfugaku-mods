/* What the parts of the pixel shift library say to each other. set.c takes the photos; focus_stack.c, focus_move.c and near_far.c move the focus between its sets; screen.c draws and
 * has the hooks; strip.c is the strip over the live view; options.c keeps what the user has chosen. */
#ifndef PIXEL_SHIFT_PARTS_H
#define PIXEL_SHIFT_PARTS_H
#include "../include/fm_pixel_shift.h"
#include "fm_focus_positions.h"
#include "stock.h"

/* Why a set or a stack ended or did not begin. screen.c has the words. The emulator tests know the numbers */
enum ps_error { E_NONE = 0,
       E_POWER_OFF = 1, E_PLAYBACK, E_MOVIE, E_NOT_REC, E_RECORD_MODE, E_CONTINUOUS, E_SELF_TIMER, E_SHUTTER_TYPE, E_IS_OFF, E_BULB,
       E_STAB_DEAD = 11,        /* an earlier command was never answered: nothing more until a restart */
       E_SCREEN = 12, E_MASKED, E_BUSY, E_KEY_HELD,             /* these four may go away by themselves: FIRE waits for them */
       E_IS_CHANGED = 16,       /* IS MODE was off when a set with `hold` began, and now it is not */
       E_BATTERY = 17, E_CARD_FULL,                             /* these two only at CHECK, and before photo 1 */
       E_STOPPED = 20, E_DIAL, E_NOT_ACCEPTED, E_NOT_OVER, E_NOT_STORED, E_KEY_QUEUE,
       E_NO_ROOM = 26,          /* `overlap`: stock did not become ready for another photo */
       E_NOT_ALL_STORED = 27,   /* `overlap`: all photos were taken, but storing them does not end */
       E_PC_ROOM = 28, E_PC_GONE,                               /* no room for another photo for the computer; it is not connected any more */
       E_STAB_NO_ANSWER = 30, E_STAB_STATUS, E_STAB_REFUSED, E_HOLD_NO_ANSWER, E_HOLD_STATUS,    /* the last two: the mode command of `hold` */
       E_ADV_BYTE = 40, E_NO_TIMER,
       E_STACK_FOCUS_MODE = 42, E_STACK_LENS, E_STACK_RANGE, E_STACK_STEP, E_FOCUS_BACK, E_FOCUS_MOVE, E_FOCUS_DEAD,                 /* the first four before photo 1. */
       E_POINTS = 53, E_TOO_MANY,                               /* before photo 1: a point is missing; more than 30 positions */
       E_NO_STACK = 56,         /* the button for a stack, but FOCUS STACK is OFF */
       E_PC_VIEW = 55 };          /* the computer shows its live view (Capture One): it takes no photo in this state */

/* options.c */
extern volatile struct FM_PixelShift_Options ps_chosen;
void ps_interval_choose(u32 interval);      /* the strip, any task */
u32 ps_start_choice(void);                  /* enum FM_PixelShift_Start, OFF while the feature is hidden */
void ps_options_tick(u32 at_rest);
u32 ps_button(u32 bit);                     /* what the button of this bit (strip.c, codes) does: 0 = nothing of ours, else 1 + enum FM_PixelShift_Button */
u32 ps_buttons(void);                       /* the bits of those that open the strip */
u32 ps_button_starts(void);                 /* one of them, or a touch gesture, starts a set or a stack */
void ps_buttons_look(void);                 /* UI task, once per pass */

/* set.c */
void ps_start(void);
void ps_tick(void);
enum screen { SCREEN_NONE, SCREEN_SHOOTING, SCREEN_STORING, SCREEN_STOPPING, SCREEN_STOPPED, SCREEN_STRIP, SCREEN_MOVING, SCREEN_MARK };     /* STRIP and MARK: only in screen.c */
u32 ps_screen(void);                        /* bits 0..7 enum screen, 8..15 photos taken, 16..23 number of photos, 24..31 seconds until the next photo, or the error code */
u32 ps_on_adv(void);                        /* the dial is on the position that starts a set */
u32 ps_ready(void);                         /* a press of the shutter button would start a set, and nothing runs */
u32 ps_dial_photos(void);
void ps_screen_back(void);                  /* DISP/BACK: ends the set or the stack */
void ps_press(u32 what);                    /* a button for a set or a stack (enum FM_PixelShift_Button) goes down: it starts it, or ends what runs */
u32 ps_pc_view_waits(void);
enum { SEEN_S1 = 1, SEEN_S2 = 2, SEEN_SHOT = 4, SEEN_IN_FLIGHT = 8, SEEN_REQUEST = 0x10, SEEN_SET = 0x20, SEEN_NO_VIEW = 0x40, SEEN_OFF = 0x80, SEEN_MASKED = 0x100, SEEN_AF = 0x200,
       SEEN_HALF = 0x400, SEEN_FULL = 0x800,                    /* what the screen shows, also for keys a computer presses */
       SEEN_OURS = 0x1000, SEEN_MOVING = 0x2000,                /* only in the record of focus_move.c */
       SEEN_BUTTON = SEEN_S1 | SEEN_S2, SEEN_STOCK = 0x1F };    /* STOCK: any bit of these: no move is possible now */
u32 ps_stack_seen(void);
u32 ps_set_running(void);
u32 ps_set_photos(void);                    /* of this set, taken */
u32 ps_set_first_over(void);                /* photo 1 of this set is exposed */
u32 ps_set_error(void);
void ps_set_again(void);                    /* the next set, as the first one */
u32 ps_set_breaks(void);                    /* between two sets: an error that ends the stack, else 0 */
void ps_set_all_over(u32 error);            /* the stack is over */
void ps_set_mask(void);                     /* the button went down between two sets: it takes no photo */

/* focus_move.c: one move of the lens */
enum result { NONE, RUNNING, ARRIVED, REFUSED, OFF_TARGET, TIMEOUT };
enum lens { LENS_OK, LENS_CANNOT, LENS_BUSY, LENS_NOT_MANUAL };
u32 ps_focus_begin(i32 target);
u32 ps_focus_poll(void);                    /* enum result of the last move */
u32 ps_focus_busy(void);                    /* a move runs, or its mask is still there: no set may begin */
u32 ps_focus_stuck(void);                   /* a move timed out and stock still waits for its end */
u32 ps_focus_limits(i32 *far, i32 *near, u32 *redrive);     /* enum lens. Targets may lie from far to near; stock pulls a change of up to `redrive` units back */
void ps_focus_tick(u32 now);

/* focus_stack.c: a set at each of several positions */
void ps_stack_arm(u32 places, u32 tenths);
void ps_stack_arm_points(void);
u32 ps_stack_on(void);
u32 ps_stack_left(void);
u32 ps_stack_place(void);
u32 ps_stack_error(void);
u32 ps_stack_ready(void);
u32 ps_stack_check(void);
u32 ps_stack_points(void);
u32 ps_stack_goes_first(void);
void ps_stack_cancel(void);
void ps_stack_tick(void);
u32 ps_stack_word(void);                    /* the position of the focus: bits 0..7 its number, 8..15 how many; 0 = none to show */
u32 ps_stack_range(u32 *from, u32 *to);     /* mm, the first and the last position; returns 0 = not known (yet) */
u32 ps_stack_steady(void);                  /* ticks since the lens has moved */
u32 ps_stack_lens(struct fm_focus_table *table, i32 *zoom, i32 *zero);     /* the table of the lens, 0 = none; and the position that is 0 in it */

/* near_far.c: the positions from two marks */
u32 ps_near_far_plan(i32 far, i32 near, u32 redrive, i16 *target, u32 *places);     /* the targets, or why there are none */
u32 ps_near_far_press(void);                /* the button went down; 1 = it marks a point */
void ps_near_far_hide(void);
void ps_near_far_tick(void);
u32 ps_near_far_word(void);                 /* the text after a mark: 0 = none, else 0x100 + another number for every mark */
u32 ps_near_far_text(u32 *value);           /* value: um of the near and the far point (0 = infinity), positions, photos; returns bits 0..7 an error, 8..9 how many points, 10 the second is the nearer one */
u32 ps_near_far_marks(void);
u32 ps_near_far_needed(void);

/* strip.c: the strip that chooses the time between photos */
u32 ps_strip(void);                         /* 0 = closed, else 0x100 + the value under the cursor */
u32 ps_strip_key(u32 message);              /* 1 = the key is ours */
void ps_strip_press(void);                  /* the button of the strip by the camera's own way, UI task */
void ps_strip_gone(void);                   /* another screen comes */
void ps_strip_tick(void);
u32 ps_strip_allowed(void);                 /* the plain live view, where the dial or a button can start a set, and nothing runs */
u32 ps_strip_magnified(void);               /* or the magnified view of the focus ring */

/* screen.c */
u32 ps_live_view_up(void);                  /* no other screen of stock's is up */
#endif
