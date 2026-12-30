/* FOCUS STACK: a pixel shift set at several positions of the focus, going away from the camera in steps of some millimetres, then back to the first.
 *
 * A layer above the set machine of set.c, which calls ps_stack_tick every 20 ms, after its own step. Nothing waits here, no loop without a bound, and every phase has a time
 * limit. The lens moves only through ps_focus_begin (focus_move.c), with all its checks, and only while no set runs:
 *   SET (a whole set, the machine is back at rest) -> LOOK (the lens is back where the set found it) -> FREE (keys up, nothing asked for) -> MOVE -> FREE (a long way takes several
 *   moves) -> REST -> SET ...
 * During a photo stock itself moves the focus, for the stopped-down aperture, and back after it (XF50 at f/5.6: 17 units; with `overlap` it can stay there for the whole set). So the
 * position counts only in LOOK, and no move of ours begins before it is steady.
 * After the last set, a cancel or an error the same FREE and MOVE bring the lens back to the first position; when that is not allowed, it stays where it is. After a move that timed
 * out: DEAD, and nothing of ours moves the lens again until a restart.
 *
 * All positions are worked out at CHECK of the first set, in lens units, with stock's table of the lens (as 0x012f6f24 does: between two points linear in 1/distance), but finer than
 * its whole millimetres (lib/focus-positions). Left out are stock's corrections for temperature and aperture: they move all positions together.
 *
 * With NEAR-FAR the positions can also come from two marks (near_far.c). Then the lens goes to the first position before the first set, and at the end back to where the user had it.
 *
 * Writes nothing outside its own data. No floating point. */
#include "parts.h"


/* ---------------------------------------------------------------- stock, read only */
#define INFINITY_AT(zoom) (0x420317u + 2 * (u32)(zoom))     /* settings of the lens: the position that is 0 in its table, */
#define SHIFT      0x420240u                                /* and what stock adds to it */
#define TABLE(zoom) ((const i16 *)(lens_distance_tables + 0xCAu * (u32)(zoom)))     /* positions, falling, */
#define DISTANCES  ((const u16 *)lens_table_distances)      /* at these distances in mm, rising; the last one is infinity */
#define LAST       100u
#define ZOOMS      100                                      /* the tables end before the settings bank at 0x01ACA4A4 */

static u32 by_points, sent_off;             /* the positions come from the two marks; the lens is on its way to the first one, or was there */
static i32 home;                            /* the user's focus */
static u32 last_um;                         /* distance of the last position, 0 = infinity */

/* ---------------------------------------------------------------- limits; ticks of 20 ms */
#define PLACES     30u
#define TENTHS_MAX 500u                     /* step: 50 mm */
#define HOP        400                      /* UNITS_MAX of focus_move.c */
#define MOVES_MAX  40u                      /* for one way */
#define NEAR_BY    1                        /* as in focus_move.c */
#define PULLED     2                        /* further away than this when the set is over and the lens at rest: somebody else has moved it */
#define STEP_MIN   2                        /* units */
#define T_REST     25u
#define T_FINGER   500u                     /* FREE: the finger on the button, */
#define T_FREE     250u                     /* and all the rest; LOOK: the lens is back at its target */
#define T_STEADY   10u                      /* the position has not changed for so long */
#define T_RETURN   75u                      /* the lens is not back from a half press after this: then it stays where it is now */

/* For a debugger and the emulator tests. Of the last stack */
enum phase { OFF, SET, FREE, MOVE, REST, DEAD, LOOK };
enum back { BACK_NOT, BACK_ON_THE_WAY, BACK_THERE, BACK_FAILED };
struct stack_record {
    u32 count;                              /* stacks since the boot */
    u32 places, step_um;                    /* what was asked for */
    u32 phase, place;                       /* now; place: 0 = the first position */
    u32 error;                              /* why it ended, enum ps_error */
    u32 distance_um;                        /* of the first position */
    i32 far, near;                          /* the limits for targets */
    u32 redrive;                            /* changes up to this many units are pulled back by stock */
    u32 moves;                              /* moves sent */
    u32 back;                               /* enum back */
    struct { i16 target, before, first, after; u16 photos, sets; } row[PLACES];     /* the lens before the set, right after photo 1 (with stock's correction) and in LOOK; sets: 1 = the set began */
};
_Static_assert(sizeof(struct stack_record) == 12 * 4 + PLACES * 12, "the tests know this layout");
X70_SHARED struct stack_record ps_stack_record;

static u32 planned;                         /* the positions are worked out */
static u32 going_back, dead;                /* on the way to the first position; a move timed out: no stack until a restart */
static u32 cancelled;                       /* error the stack ends with as soon as the lens is at rest or the set is over */
static i32 last_position;                   /* in the last tick; ticks since it changed: */
static u32 steady;
static i32 goal;                            /* where the lens has to go now */
static u32 waited, finger, way;               /* ticks in the phase; those with the finger on the button; moves on the way to goal */
static u32 finger_up;                       /* the button was up since the set began: a press now is a new one */
static u32 looked;                          /* the position after photo 1 is noted */
static i32 rest_at;                         /* where the lens was before the press: the user's focus */
static u32 settling;                        /* ticks CHECK waits for it */

/* ---------------------------------------------------------------- positions and distances */

/* the table of the lens now, 0 = it has none, and the position that is 0 in it */
CODE u32 ps_stack_lens(struct fm_focus_table *table, i32 *zoom, i32 *zero) {
    *zoom = ZOOM();
    if (*zoom < 0 || *zoom >= ZOOMS)
        return 0;
    table->units = TABLE(*zoom);
    table->mm = DISTANCES;
    table->last = LAST;
    if (!FM_FocusTable_valid(table))
        return 0;
    *zero = (i16)SETTING_16(INFINITY_AT(*zoom)) + (i16)SETTING_16(SHIFT);
    return 1;
}

CODE u32 ps_stack_steady(void) {
    return steady;
}

/* the targets from the two marks */
CODE static u32 plan_points(void) {
    struct stack_record *r = &ps_stack_record;
    struct fm_focus_table table;
    i16 target[PLACES];
    i32 zoom, zero;
    u32 k, places = 0, error;
    if (!ps_stack_lens(&table, &zoom, &zero))
        return E_STACK_LENS;
    error = ps_near_far_plan(r->far, r->near, r->redrive, target, &places);
    if (error != E_NONE)
        return error;
    for (k = 0; k < places && k < PLACES; k++)
        r->row[k].target = target[k];
    home = POSITION;
    r->distance_um = FM_FocusTable_distance(&table, target[0] - zero);
    last_um = FM_FocusTable_distance(&table, target[places - 1] - zero);
    r->places = places;
    return E_NONE;
}

/* All targets, from the present position. Every one from the distance of the first, so that no error adds up. Returns why there can be no stack */
CODE static u32 plan(void) {
    struct stack_record *r = &ps_stack_record;
    struct fm_focus_table table;
    i32 zoom, zero, at = POSITION, last = at, to;
    u32 lens, k, there, small = 0;
    if (dead)
        return E_FOCUS_DEAD;
    lens = ps_focus_limits(&r->far, &r->near, &r->redrive);
    if (lens != LENS_OK)
        return lens == LENS_NOT_MANUAL ? E_STACK_FOCUS_MODE : lens == LENS_BUSY ? E_BUSY : E_STACK_LENS;
    if (by_points)
        return plan_points();
    if (!ps_stack_lens(&table, &zoom, &zero))
        return E_STACK_LENS;
    r->distance_um = FM_FocusTable_distance(&table, at - zero);
    r->row[0].target = (i16)at;
    if (r->distance_um == 0)
        return E_STACK_RANGE;
    for (k = 1; k < r->places; k++) {
        to = zero + FM_FocusTable_position(&table, r->distance_um + k * r->step_um, &there);
        if (!there || to < r->far || to > r->near)
            return E_STACK_RANGE;
        if (last - to < (i32)r->redrive + 1 || last - to < STEP_MIN)
            small = 1;
        r->row[k].target = (i16)to;
        last = to;
    }
    return small ? E_STACK_STEP : E_NONE;
}

/* ---------------------------------------------------------------- for set.c */
CODE static void go_to(i32 position);

/* a stack, with the set that is just being started. places 0 or 1: none */
CODE void ps_stack_arm(u32 places, u32 tenths) {
    volatile u32 *w = (volatile u32 *)&ps_stack_record;
    u32 i, count = ps_stack_record.count;
    if (places < 2 || places > PLACES || tenths == 0 || tenths > TENTHS_MAX)
        return;
    for (i = 0; i < sizeof(ps_stack_record) / 4; i++)
        w[i] = 0;
    ps_stack_record.count = count + 1;
    ps_stack_record.places = places;
    ps_stack_record.step_um = tenths * 100;
    ps_stack_record.phase = SET;
    planned = going_back = cancelled = looked = finger_up = settling = steady = 0;
    by_points = sent_off = 0;
}

/* the same with the two marks: how many positions, CHECK finds out */
CODE void ps_stack_arm_points(void) {
    ps_stack_arm(2, 1);
    ps_stack_record.places = ps_stack_record.step_um = 0;
    by_points = 1;
}

/* CHECK of the first set, before it looks for room for all photos: 0 = the targets are there */
CODE u32 ps_stack_points(void) {
    return by_points && ps_stack_record.phase == SET && !planned && ps_stack_record.places == 0 ? plan() : E_NONE;
}

/* the end of that CHECK: 1 = no set yet, first the lens goes to the first position */
CODE u32 ps_stack_goes_first(void) {
    if (!by_points || sent_off || ps_stack_record.phase != SET)
        return 0;
    sent_off = planned = 1;
    go_to(ps_stack_record.row[0].target);
    return 1;
}

CODE u32 ps_stack_on(void) {
    return ps_stack_record.phase != OFF;
}

/* positions that are still to come, with the present one; 1 without a stack and on the way back */
CODE u32 ps_stack_left(void) {
    if (ps_stack_record.places == 0)        /* not worked out yet */
        return 1;
    return ps_stack_on() && !going_back ? ps_stack_record.places - ps_stack_record.place : 1;
}

CODE u32 ps_stack_place(void) {
    return ps_stack_on() ? ps_stack_record.place : 0;
}

/* why it ends, as long as the lens is on its way back */
CODE u32 ps_stack_error(void) {
    return ps_stack_record.error;
}

/* for the screen: bits 0..7 the number of the position, 1 = the first, 8..15 how many; 0 = nothing to show */
CODE u32 ps_stack_word(void) {
    if (ps_stack_record.places == 0)
        return 0;
    return ps_stack_on() && !going_back ? (ps_stack_record.place + 1) | ps_stack_record.places << 8 : 0;
}

/* for the screen: from where to where, in mm from the sensor. 0 = not worked out yet */
CODE u32 ps_stack_range(u32 *from, u32 *to) {
    const struct stack_record *r = &ps_stack_record;
    if (!ps_stack_on() || !planned)
        return 0;
    *from = (r->distance_um + 500) / 1000;
    *to = (r->distance_um + (r->places - 1) * r->step_um + 500) / 1000;
    if (by_points)
        *to = (last_um + 500) / 1000;       /* 0 = infinity */
    return 1;
}

/* CHECK of the first set waits for this. A half press moves the lens too, for the stopped-down aperture (XF50 at f/5.6: 17 units), and stock moves it back up to half a second after
 * the button is let go of. All positions are counted from the user's focus, so not from there */
CODE u32 ps_stack_ready(void) {
    i32 far, near, off = POSITION - rest_at;
    u32 redrive;
    if (ps_stack_record.phase != SET || planned || ++settling >= T_FREE)
        return 1;
    if ((ps_stack_seen() & SEEN_STOCK) || steady < T_STEADY || ps_focus_limits(&far, &near, &redrive) == LENS_BUSY)
        return 0;
    return (off <= NEAR_BY && off >= -NEAR_BY) || settling >= T_RETURN;
}

/* CHECK of every set: 0 = go */
CODE u32 ps_stack_check(void) {
    struct stack_record *r = &ps_stack_record;
    u32 error;
    if (r->phase != SET)
        return E_NONE;
    if (!planned) {
        error = plan();
        if (error != E_NONE)
            return error;
        planned = 1;
    }
    r->row[r->place].before = POSITION;
    r->row[r->place].sets = 1;
    return E_NONE;
}

CODE void ps_stack_cancel(void) {
    if (ps_stack_on() && !going_back && cancelled == E_NONE)
        cancelled = E_STOPPED;
}

/* ---------------------------------------------------------------- every tick */
CODE static void to_phase(u32 phase) {
    ps_stack_record.phase = phase;
    waited = finger = 0;
}

CODE static void over(void) {
    to_phase(OFF);
    ps_set_all_over(ps_stack_record.error);
}

CODE static void go_to(i32 position) {
    goal = position;
    way = 0;
    to_phase(FREE);
}

CODE static u32 at_goal(void) {
    i32 off = POSITION - goal;
    return off <= NEAR_BY && off >= -NEAR_BY;
}

/* the end, good or bad: back to the first position. Nearer than near, where our moves must not go: to near */
CODE static void leave(u32 error) {
    struct stack_record *r = &ps_stack_record;
    r->error = error;
    going_back = 1;
    cancelled = E_NONE;
    if (!planned || error == E_POWER_OFF) {
        over();
        return;
    }
    r->back = BACK_ON_THE_WAY;
    if (by_points) {                        /* to where the user had it, as far as our moves may go */
        go_to(home > r->near ? r->near : home < r->far ? r->far : home);
        return;
    }
    go_to(r->row[0].target < r->near ? r->row[0].target : r->near);
}

/* a move is not possible. On the way back: nothing is tried again */
CODE static void no_move(u32 error) {
    if (!going_back) {
        leave(error);
        return;
    }
    ps_stack_record.back = BACK_FAILED;
    over();
}

CODE static void do_set(void) {
    struct stack_record *r = &ps_stack_record;
    if (planned && !looked && ps_set_first_over()) {
        looked = 1;
        r->row[r->place].first = POSITION;
    }
    if (ps_set_running())
        return;
    r->row[r->place].photos = (u16)ps_set_photos();
    r->error = ps_set_error();              /* the screen shows it from now on */
    if (planned && r->error != E_POWER_OFF)
        to_phase(LOOK);
    else
        leave(r->error);
}

/* Is the lens where the set found it? It gets some time for that. Also after an error or a cancel: stock may still be moving it back */
CODE static void do_look(u32 seen) {
    struct stack_record *r = &ps_stack_record;
    i32 at = POSITION, off = at - r->row[r->place].target;
    u32 there = off <= PULLED && off >= -PULLED, error = r->error;
    if (!(there && seen == 0 && steady >= T_STEADY) && (seen & SEEN_BUTTON ? ++finger < T_FINGER : ++waited < T_FREE))
        return;
    r->row[r->place].after = (i16)at;
    if (error == E_NONE && cancelled && r->place + 1 < r->places)
        error = cancelled;
    if (error == E_NONE && !there)
        error = E_FOCUS_BACK;
    if (error != E_NONE || r->place + 1 >= r->places)
        leave(error);
    else {
        r->place++;
        go_to(r->row[r->place].target);
    }
}

CODE static void do_free(u32 seen) {
    i32 units = goal - POSITION, far, near;
    u32 result, redrive;
    if (steady < T_STEADY && ++waited < T_FREE)
        return;
    if (at_goal()) {
        if (!going_back)
            to_phase(REST);
        else {
            ps_stack_record.back = BACK_THERE;
            over();
        }
        return;
    }
    if (seen != 0 || ps_focus_busy() || steady < T_STEADY) {
        if (seen & SEEN_BUTTON ? ++finger >= T_FINGER : ++waited >= T_FREE)
            no_move(E_FOCUS_MOVE);
        return;
    }
    if (ps_focus_limits(&far, &near, &redrive) == LENS_BUSY) {     /* the lens task is doing something else (its aperture, say) though the focus rests: ps_focus_begin would refuse */
        if (++waited >= T_FREE)
            no_move(E_FOCUS_MOVE);
        return;
    }
    if (units > HOP)
        units = HOP;
    if (units < -HOP)
        units = -HOP;
    result = ++way > MOVES_MAX ? REFUSED : ps_focus_begin(POSITION + units);
    if (result == RUNNING) {
        ps_stack_record.moves++;
        to_phase(MOVE);
    } else
        no_move(E_FOCUS_MOVE);
}

/* focus_move.c has the time limit */
CODE static void do_move(void) {
    u32 result = ps_focus_poll();
    if (result == RUNNING)
        return;
    if (result == TIMEOUT) {
        dead = 1;
        ps_stack_record.error = E_FOCUS_DEAD;
        ps_stack_record.back = BACK_FAILED;
        going_back = 1;
        to_phase(DEAD);
    } else if (result == ARRIVED)
        to_phase(FREE);
    else
        no_move(E_FOCUS_MOVE);
}

CODE void ps_stack_tick(void) {
    struct stack_record *r = &ps_stack_record;
    u32 seen, error;
    seen = ps_stack_seen();
    steady = POSITION == last_position ? steady + 1 : 0;
    last_position = POSITION;
    if (r->phase == OFF) {
        if (seen == 0 && steady >= T_STEADY)
            rest_at = last_position;
        return;
    }
    if (finger_up && (seen & SEEN_BUTTON) && !going_back) {     /* a new press ends the stack, in every phase */
        finger_up = 0;
        ps_screen_back();
        if (!ps_set_running())
            ps_set_mask();
    } else if (planned && !(seen & SEEN_BUTTON))
        finger_up = 1;
    if (r->phase == SET) {
        do_set();
        return;
    }
    error = ps_set_breaks();
    if (error == E_POWER_OFF) {             /* also in a move: focus_move.c has given it up already */
        r->error = error;
        over();
        return;
    }
    if (r->phase == LOOK) {
        do_look(seen);
        return;
    }
    if (r->phase == MOVE) {                 /* a move is never broken off */
        do_move();
        return;
    }
    if (r->phase == DEAD) {
        if (!ps_focus_stuck())
            over();
        return;
    }
    if (!going_back && (error != E_NONE || cancelled)) {
        leave(error != E_NONE ? error : cancelled);
        return;
    }
    if (r->phase == FREE)
        do_free(seen);
    else if (++waited >= T_REST) {
        looked = 0;
        r->phase = SET;
        ps_set_again();
    }
}
