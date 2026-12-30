/* One focus move of a lens in manual focus, for focus_stack.c.
 *
 * Stock's lens task does the move: MOVE sends it a message and returns at once. set.c calls ps_focus_tick every 20 ms,
 * and everything here happens in that tick, but for the callback, which only sets a flag. Nothing waits, there is no loop, and a move has a time limit.
 *
 * Two moves at once must never happen: stock's own drives at a half and a full press use the same place for their arguments, and the callback of one of them would get lost, for which
 * the release waits without a limit. So a move begins only when nothing is pressed, taken, asked for or moving, and while it runs stock's release mask keeps the button from starting
 * anything.
 *
 * Writes outside its own data: only the release mask (1 during a move, 0 only to take that 1 back). Calls: MOVE, STOP (only after a timeout), and functions that only
 * read. None of the functions called here uses floating point. */
#include "parts.h"



/* ---------------------------------------------------------------- stock functions */
#define MOVE       ((u32 (*)(void (*)(void), i32, u32, u32, u32, u32, u32))lens_focus_move)     /* (callback, units, 2, 1, 0, kind, 4), as stock in manual focus (0x023440c8);
                                                                                              * message 0x1680; 0 = sent. The callback comes when the move is over, and just the
                                                                                              * same when the lens task refuses it */
#define KIND       0x15u                    /* manual focus, still */
#define STOP       ((u32 (*)(void))lens_focus_stop)             /* message 0x1684 */
#define ROOM       ((i32 (*)(u32, i32))lens_focus_room)         /* (1 = far, 0 = near; zoom) units from here to that limit: <= 0, >= 0 */
#define FOCUS_MODE ((u32 (*)(u32))lens_focus_mode)              /* (record; ~0 = the present one): 0 = manual */

/* ---------------------------------------------------------------- stock state, read only but for the mask */
#define MOVING       R8(lens_focus_moving)
#define MOVING_2     R8(lens_focus_moving_2)
#define ERROR_ZOOM   R8(lens_error_zoom)
#define ERROR_FOCUS  R8(lens_error_focus)
#define ERROR_IRIS   R8(lens_error_iris)
#define LENS_STATE   (*(volatile i16 *)lens_task_state)         /* 2 = idle */
#define SLOT_BUSY    R8(lens_move_slot_busy)                        /* message 0x1680 */
#define SLOT_BUSY_2  R8(lens_ring_slot_busy)                        /* message 0x1681: the focus ring */
#define NO_LENS_FOCUS  0x4200AEu                            /* 1 = the lens task does nothing for the focus */
#define NO_DISTANCES   0x420009u                            /* 1 = the lens has no distance scale */
#define REDRIVE        0x421770u                            /* stock moves the lens back at a release when it is further away than this, */
#define REDRIVE_TIMES  0x81FFu                              /* times this */

/* ---------------------------------------------------------------- limits; ticks of 20 ms */
#define UNITS_MAX 400
#define MARGIN    4
#define NEAR_BY   1                         /* so close to the target counts as arrived */
#define T_REST    5u
#define T_MOVE    150u
#define T_QUIET   50u                       /* after a timeout: the lens task has nothing of ours any more */
#define T_BUTTON  5u                        /* the mask stays so long after a press during the move was let go of */

enum reason { R_NONE, R_SET, R_BUTTON, R_SHOT, R_REQUEST, R_NO_VIEW, R_OFF, R_MASKED, R_NOT_MANUAL, R_LENS_STATE, R_LENS_BUSY, R_SLOT, R_SETTING, R_TOO_FAR, R_LIMIT, R_NOT_ANSWERED,
              R_NOT_SENT, R_NO_CALLBACK, R_STILL_MOVING, R_ALREADY };

/* For a debugger and the emulator tests. Of the last move or refusal; then the last 32 changes of the position, whoever made them */
#define CHANGES 32u
struct move_record {
    u32 count;                              /* moves and refusals since the boot */
    u32 result, reason;
    i32 before, target, after;
    u32 callback_ticks, ticks;              /* until the callback; in all */
    i32 lens_state;                         /* when it was asked for */
    i32 far, near;                          /* the limits, without our margin; 0, 0 = refused before they were read */
    u32 redrive, redrive_times;             /* read together with the limits */
    u32 sent, stopped;                      /* what MOVE returned; STOP was sent */
    u32 seen;                               /* when it was asked for */
    u32 changes;                            /* the newest is change[(changes - 1) % 32] */
    struct { u32 tick; i16 position; u16 seen; } change[CHANGES];
};
_Static_assert(sizeof(struct move_record) == 17 * 4 + CHANGES * 8, "the tests know this layout");
X70_SHARED struct move_record ps_focus_record;

static u32 focus_now, focus_began, focus_rest;      /* the tick; when the move began; ticks since the lens is at rest */
static volatile u32 focus_answered;                 /* written by the callback (lens task) */
static u32 focus_owed, focus_quiet;                 /* a callback has not come yet, also after a timeout; ticks in which the lens task looked idle meanwhile */
static u32 focus_mask, focus_button, focus_up;      /* the mask is 1 because of us; the button was pressed meanwhile; ticks since it is up */

CODE void ps_focus_answer(void) {
    focus_answered = 1;
}
void ps_focus_answer_cb(void);
FM_ALIGNED_CALLBACK(ps_focus_answer_cb, ps_focus_answer)

/* ---------------------------------------------------------------- the release mask. Not mask_set of set.c: that one belongs to a press that starts a set */
CODE static void mask_on(void) {
    RELEASE_MASKED = 1;
    focus_mask = 1;
    __asm__ volatile("dmb" ::: "memory");
}

CODE static void mask_off(void) {
    RELEASE_MASKED = 0;
    focus_mask = 0;
}

/* A move timed out and stock's place for the arguments is still taken: a release now would wait for that place without a limit */
CODE u32 ps_focus_stuck(void) {
    return ps_focus_record.result == TIMEOUT && focus_mask && SLOT_BUSY != 0;
}

/* Every tick. During the move, and while it is stuck: stock takes the mask back whenever S1 is let go of, so it is set again. After it: 0 at once, but when the button is still down (or was a moment ago) only
 * when it is up, or that press would go on to a photo without its half press; mostly stock is faster with that */
CODE static void mask_watch_focus(u32 seen) {
    if (!focus_mask)
        return;
    if (seen & SEEN_BUTTON)
        focus_button = 1;
    focus_up = seen & SEEN_BUTTON ? 0 : focus_up + 1;
    if (ps_focus_record.result == RUNNING || (ps_focus_stuck() && !(seen & SEEN_OFF)))
        mask_on();
    else if (RELEASE_MASKED == 0)
        focus_mask = 0;
    else if ((seen & SEEN_OFF) || !focus_button || focus_up >= T_BUTTON)
        mask_off();
}

/* ---------------------------------------------------------------- the move */
CODE static u32 lens_busy(void) {
    return MOVING | MOVING_2 | ERROR_ZOOM | ERROR_FOCUS | ERROR_IRIS;
}

CODE static u32 finish(u32 result, u32 reason) {
    struct move_record *r = &ps_focus_record;
    r->result = result;
    r->reason = reason;
    r->after = POSITION;
    return result;
}

/* why a move must not begin now: what the camera does */
CODE static u32 why_not(u32 seen) {
    if (seen & SEEN_OFF)        return R_OFF;
    if (seen & SEEN_SET)        return R_SET;
    if (seen & SEEN_BUTTON)     return R_BUTTON;
    if (seen & (SEEN_SHOT | SEEN_IN_FLIGHT)) return R_SHOT;
    if (seen & SEEN_REQUEST)    return R_REQUEST;
    if (seen & SEEN_MASKED)     return R_MASKED;
    if (seen & SEEN_NO_VIEW)    return R_NO_VIEW;
    if ((seen & SEEN_AF) || (FOCUS_MODE(~0u) & 0xFFu) != 0) return R_NOT_MANUAL;
    return R_NONE;
}

/* the lens: also right in front of MOVE */
CODE static u32 why_not_lens(void) {
    if (LENS_STATE != 2)        return R_LENS_STATE;
    if (lens_busy() != 0)       return R_LENS_BUSY;
    if (SLOT_BUSY != 0 || SLOT_BUSY_2 != 0) return R_SLOT;
    return R_NONE;
}

/* A move to `target`. Everything is looked at in the tick that sends it. Returns RUNNING, REFUSED (nothing was sent; the reason is in the record), or ARRIVED when it is there already.
 * While another move runs: REFUSED, and the record stays the one of that move */
CODE u32 ps_focus_begin(i32 target) {
    struct move_record *r = &ps_focus_record;
    u32 seen = ps_stack_seen(), why;
    i32 at = POSITION, units = target - at, zoom;
    if (r->result == RUNNING)
        return REFUSED;
    r->count++;
    r->before = at;
    r->target = target;
    r->callback_ticks = r->ticks = 0;
    r->lens_state = LENS_STATE;
    r->far = r->near = 0;
    r->redrive = r->redrive_times = 0;
    r->sent = r->stopped = 0;
    r->seen = seen;
    why = why_not(seen);
    if (why == R_NONE)
        why = why_not_lens();
    if (why == R_NONE && focus_owed)
        why = R_NOT_ANSWERED;
    if (why != R_NONE)
        return finish(REFUSED, why);
    if ((SETTING(NO_LENS_FOCUS) & 0xFFu) == 1 || (SETTING(NO_DISTANCES) & 0xFFu) == 1)
        return finish(REFUSED, R_SETTING);
    zoom = ZOOM();
    r->far = at + ROOM(1, zoom);
    r->near = at + ROOM(0, zoom);
    r->redrive = SETTING_16(REDRIVE) & 0xFFFFu;
    r->redrive_times = SETTING(REDRIVE_TIMES) & 0xFFu;
    if (units > UNITS_MAX || units < -UNITS_MAX)
        return finish(REFUSED, R_TOO_FAR);
    if (units == 0)
        return finish(ARRIVED, R_ALREADY);
    if (target < r->far + MARGIN || target > r->near - MARGIN)
        return finish(REFUSED, R_LIMIT);
    /* first the mask, then once more all that can change under us: a press from now on starts nothing */
    focus_button = focus_up = 0;
    mask_on();
    why = why_not(ps_stack_seen() & ~(u32)SEEN_MASKED);
    if (why == R_NONE)
        why = why_not_lens();
    if (why == R_NONE && POSITION != at)
        why = R_LENS_BUSY;
    if (why != R_NONE) {
        mask_off();
        return finish(REFUSED, why);
    }
    focus_answered = 0;
    focus_owed = 1;
    focus_quiet = focus_rest = 0;
    focus_began = focus_now;
    __asm__ volatile("dmb" ::: "memory");
    r->sent = MOVE(ps_focus_answer_cb, units, 2, 1, 0, KIND, 4);
    if (r->sent != 0) {
        focus_owed = 0;
        mask_off();
        return finish(REFUSED, R_NOT_SENT);
    }
    r->after = at;
    r->reason = R_NONE;
    r->result = RUNNING;
    return RUNNING;
}

/* For focus_stack.c: may this lens be moved, how far do our moves go (with the margin), and up to how many units stock takes a change back at a release. Only reads */
CODE u32 ps_focus_limits(i32 *far, i32 *near, u32 *redrive) {
    i32 at, zoom;
    if ((ps_stack_seen() & SEEN_AF) || (FOCUS_MODE(~0u) & 0xFFu) != 0)
        return LENS_NOT_MANUAL;
    if ((SETTING(NO_LENS_FOCUS) & 0xFFu) == 1 || (SETTING(NO_DISTANCES) & 0xFFu) == 1)
        return LENS_CANNOT;
    if (why_not_lens() != R_NONE)
        return LENS_BUSY;
    at = POSITION;
    zoom = ZOOM();
    *far = at + ROOM(1, zoom) + MARGIN;
    *near = at + ROOM(0, zoom) - MARGIN;
    *redrive = (SETTING_16(REDRIVE) & 0xFFFFu) * (SETTING(REDRIVE_TIMES) & 0xFFu);
    return LENS_OK;
}

/* enum result of the last move; the reason is in the record */
CODE u32 ps_focus_poll(void) {
    return ps_focus_record.result;
}

/* 1 = a move runs, or its mask is still there: no set may begin */
CODE u32 ps_focus_busy(void) {
    return ps_focus_record.result == RUNNING || focus_mask;
}

CODE static void focus_step(u32 seen) {
    struct move_record *r = &ps_focus_record;
    u32 still = MOVING != 0 || SLOT_BUSY != 0;
    i32 off;
    r->ticks = focus_now - focus_began;
    if (focus_answered && r->callback_ticks == 0)
        r->callback_ticks = r->ticks;
    if (seen & SEEN_OFF) {                  /* nothing more is sent to a camera that switches off */
        finish(TIMEOUT, R_OFF);
        return;
    }
    focus_rest = focus_answered && !still ? focus_rest + 1 : 0;
    if (focus_rest > T_REST) {
        off = POSITION - r->target;
        finish(off <= NEAR_BY && off >= -NEAR_BY ? ARRIVED : OFF_TARGET, R_NONE);
    } else if (r->ticks >= T_MOVE) {
        STOP();
        r->stopped = 1;
        finish(TIMEOUT, focus_answered ? R_STILL_MOVING : R_NO_CALLBACK);
    }
}

/* the callback of a move that timed out may come later, and must not count for the next one */
CODE static void watch_owed(void) {
    if (!focus_owed)
        return;
    if (ps_focus_record.result != RUNNING)
        focus_quiet = why_not_lens() == R_NONE ? focus_quiet + 1 : 0;
    if (focus_answered || focus_quiet >= T_QUIET)
        focus_owed = 0;
}

CODE static void watch_position(u32 seen) {
    struct move_record *r = &ps_focus_record;
    u32 i = (r->changes - 1) % CHANGES;
    i16 at = POSITION;
    if (r->changes != 0 && r->change[i].position == at)
        return;
    i = r->changes % CHANGES;
    r->change[i].tick = focus_now;
    r->change[i].position = at;
    r->change[i].seen = (u16)(seen | (r->result == RUNNING ? SEEN_OURS : 0) | (MOVING ? SEEN_MOVING : 0));
    r->changes++;
}

/* every 20 ms; now: the tick */
CODE void ps_focus_tick(u32 now) {
    u32 seen = ps_stack_seen();
    focus_now = now;
    watch_position(seen);
    if (ps_focus_record.result == RUNNING)
        focus_step(seen);
    watch_owed();
    mask_watch_focus(seen);
}
