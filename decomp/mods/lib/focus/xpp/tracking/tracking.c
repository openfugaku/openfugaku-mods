/* Continuous AF reads the values of the AF-C custom set in use through three
 * functions, one for each value, and nothing else calls them. The feature answers
 * after stock.
 *
 * Stock's tracker takes a distance that jumped once the jump has lasted for a time
 * it computes when continuous AF starts, the same for a jump closer and a jump
 * away. It has one caller, so the time can be another for a single measurement:
 * this file sets it for a jump away and puts stock's back.
 *
 * What stock calls a jump depends on the depth of focus only. The longer and faster
 * the lens, the more of these depths a person crosses at every step: at 75 mm f/1.2
 * somebody who walks away jumps all the time. So the measurements that stock
 * did not take are followed here, and a subject that moves on gets a time of its own. */
/* Runs in stock's own tasks, inside a hook: no VFP or NEON. */
#if defined(A7_CARD_TARGET) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#pragma GCC optimize("no-tree-loop-distribute-patterns")
#endif
#include <stdbool.h>
#include "x70mod.h"
#include "../../include/fm_focus_tracking.h"

enum { UI_REC = 3, DRIVE_MOVIE = 0x2c };

typedef int Reader(unsigned int context);

extern const volatile unsigned char ui_mode, movie_drive, input_focus_mode, ui_capture_state, menu_open;
enum { CAF_MULTI = 5, CAF_ZONE = 7, S1_ACTIVE = 1 };

enum {
    STATE_INDEX = 6, STATE_SENSITIVITY = 0xb,
    /* a record: one measurement and what the tracker made of it */
    RECORD_NUMBER = 0xc,                        /* 0: the first since continuous AF started */
    RECORD_DEPTH = 0x2c,                        /* one depth of focus, as a way of the lens */
    RECORD_OUTCOME = 0x153a, STARTED_OVER = 3,  /* the jump lasted long enough */
    RECORD_TARGET = 0x1572, RECORD_STATUS = 0x1577, RECORD_POSITION = 0x1578, RECORD_TIME = 0x1580,
    /* Stock keeps 100 records, and the followed one must not be written over. */
    WAITED_MAX = 80,
    NOWHERE = 0x10000,
    /* A subject that moves on: so many measurements, one behind the other, each at a
     * quarter of the speed of the way before them or faster, over so many depths of focus. */
    STEPS = 4, STEP_SHARE = 4, STEP_DEPTHS = 3,
    /* Or so many that it could have reached at one and a half times the speed it had,
     * which is that of its last 120 ms or more. */
    REACHED = 2, REACH_TIME = 400, SPEED_TIME = 120,
    LONG_AGO = 4000                             /* keeps the products below in 32 bits */
};

extern void af_tracker(void);
extern unsigned char *af_tracker_record(int index);
extern volatile unsigned char af_tracker_state[];
extern volatile unsigned int af_tracker_hold;
extern unsigned char *volatile af_tracker_followed;
extern const char af_tracker_call[];

static FM_FocusTrackingFn *volatile current;

void FM_Focus_setTracking(FM_FocusTrackingFn *tracking)
{
    current = tracking;
}

static int answer(enum FM_FocusTrackingValue value, int stock)
{
    FM_FocusTrackingFn *const tracking = current;
    if (!tracking || ui_mode != UI_REC || movie_drive == DRIVE_MOVIE) return stock;
    /* Use the same focus-mode numbering as faces/xpp/detector.c.
     * Sample S1 at the read, so no release event can be lost. */
    const int held = input_focus_mode == CAF_ZONE && ui_capture_state == S1_ACTIVE && !menu_open;
    return tracking(value, stock, held);
}

void FM_FocusTrackingXpp_sensitivity_stock(void);
void FM_FocusTrackingXpp_speed_stock(void);
void FM_FocusTrackingXpp_zone_stock(void);

int FM_FocusTrackingXpp_sensitivity(unsigned int *args)
{
    args[0] = (unsigned int)answer(FM_FOCUS_TRACKING_SENSITIVITY,
                                   FM_ENTRY_ARGS_STOCK(FM_FocusTrackingXpp_sensitivity, Reader)(args[0]));
    return 1;
}

int FM_FocusTrackingXpp_speed(unsigned int *args)
{
    args[0] = (unsigned int)answer(FM_FOCUS_TRACKING_SPEED,
                                   FM_ENTRY_ARGS_STOCK(FM_FocusTrackingXpp_speed, Reader)(args[0]));
    return 1;
}

int FM_FocusTrackingXpp_zone(unsigned int *args)
{
    args[0] = (unsigned int)answer(FM_FOCUS_TRACKING_ZONE,
                                   FM_ENTRY_ARGS_STOCK(FM_FocusTrackingXpp_zone, Reader)(args[0]));
    return 1;
}

/* Jumps away from the camera, and those of them that ended with the subject found
 * again after stock would have let go. */
volatile unsigned int FM_FocusTrackingXpp_away, FM_FocusTrackingXpp_kept;
/* Moving subjects taken before stock would have. */
volatile unsigned int FM_FocusTrackingXpp_moved;

struct sight { int place; unsigned int seen; };

/* Positions grow towards the camera. */
static struct {
    int place;                                  /* where the followed subject is */
    int behind;                                 /* where it was before something closer took over, or NOWHERE */
    int away;                                   /* the last measurement farther than that */
    unsigned int seen;                          /* when the subject was last measured */
    unsigned char farther, waited;
    struct sight before, recent;                /* the subject a little earlier, for its speed */
    struct sight first, last;                   /* of the measurements not taken, one behind the other */
    unsigned char steps, reached;
    bool moving;
} followed;

static unsigned int apart(int a, int b)
{
    return (unsigned int)(a > b ? a - b : b - a);
}

static unsigned int between(unsigned int earlier, unsigned int later, unsigned int most)
{
    return later - earlier < most ? later - earlier : most;
}

static bool sameWay(int a, int b)
{
    return (a > 0 && b > 0) || (a < 0 && b < 0);
}

/* The subject is where the tracker took it. */
static void taken(struct sight sight, bool fresh)
{
    if (fresh) followed.before = followed.recent = sight;
    else if (sight.seen - followed.recent.seen >= SPEED_TIME) {
        followed.before = followed.recent;
        followed.recent = sight;
    }
    followed.steps = followed.reached = 0;
    followed.moving = false;
}

/* A measurement the tracker did not take. The background stays where it is; the
 * subject goes on. */
static void notTaken(struct sight sight, unsigned int depth)
{
    const int place = followed.place, went = place - followed.before.place;
    const bool reach = sameWay(sight.place - place, went) &&
                       apart(sight.place, place) * between(followed.before.seen, followed.seen, LONG_AGO) * 2 <=
                           apart(went, 0) * between(followed.seen, sight.seen, REACH_TIME) * 3;
    const bool step = followed.steps && sameWay(sight.place - followed.last.place, followed.first.place - place) &&
                      apart(sight.place, followed.last.place) *
                              between(followed.seen, followed.first.seen, LONG_AGO) * STEP_SHARE >=
                          apart(followed.first.place, place) * between(followed.last.seen, sight.seen, LONG_AGO);
    if (!reach) followed.reached = 0;
    else if (followed.reached < REACHED) ++followed.reached;
    if (!step) {
        followed.first = sight;
        followed.steps = 1;
    } else if (followed.steps < STEPS) ++followed.steps;
    followed.last = sight;
    followed.moving = followed.reached == REACHED ||
                      (followed.steps == STEPS && apart(sight.place, followed.first.place) >= STEP_DEPTHS * depth);
}

__attribute__((used)) static void track(void)
{
    unsigned char *const record = af_tracker_record(*(const volatile unsigned short *)(af_tracker_state + STATE_INDEX));
    const bool first = !record[RECORD_NUMBER];
    const unsigned int hold = af_tracker_hold;
    /* Single AF goes through the tracker too. */
    const unsigned int mode = input_focus_mode;
    const bool ask = !first && mode >= CAF_MULTI && mode <= CAF_ZONE && !menu_open;
    const unsigned int farther = ask ? (unsigned int)answer(FM_FOCUS_TRACKING_FARTHER, (int)hold) : hold;
    const unsigned int moving =
        ask && followed.moving ? (unsigned int)answer(FM_FOCUS_TRACKING_MOVING, (int)hold) : hold;
    const unsigned char sensitivity = af_tracker_state[STATE_SENSITIVITY];
    unsigned int wait = hold;
    if (moving < hold) wait = moving;
    else if (farther > hold && followed.farther && followed.waited < WAITED_MAX) {
        ++followed.waited;
        wait = farther;
    }
    /* 0 takes every jump at once and leaves no measurement to tell which way it goes. */
    if (farther > hold && !sensitivity) af_tracker_state[STATE_SENSITIVITY] = 1;
    if (wait != hold) af_tracker_hold = wait;
    af_tracker();
    if (wait != hold) af_tracker_hold = hold;
    if (farther > hold) af_tracker_state[STATE_SENSITIVITY] = sensitivity;

    const int target = *(const short *)(record + RECORD_TARGET);
    const unsigned int now = *(const unsigned int *)(record + RECORD_TIME);
    if (first || af_tracker_followed == record) {
        const bool started_over = !first && record[RECORD_OUTCOME] == STARTED_OVER;
        /* Stock also starts over on the subject itself when it is back after that time. */
        if (!first && followed.waited && now - followed.seen > hold && 2 * target > followed.place + followed.away)
            ++FM_FocusTrackingXpp_kept;
        if (started_over && wait < hold) ++FM_FocusTrackingXpp_moved;
        /* Something closer took over: a jump back to where the subject was is no
         * jump to the background, so it gets stock's time. */
        if (first || started_over)
            followed.behind = started_over && target > followed.place ?
                                  followed.place - (target - followed.place) / 2 : NOWHERE;
        followed.place = target;
        followed.seen = now;
        followed.farther = followed.waited = 0;
        taken((struct sight){target, now}, first || started_over);
    } else if (record[RECORD_STATUS] < 2) {
        const int position = *(const short *)(record + RECORD_POSITION);
        const bool behind = position < (followed.behind == NOWHERE ? followed.place : followed.behind);
        if (behind && !followed.farther) ++FM_FocusTrackingXpp_away;
        followed.farther = behind;
        if (behind) followed.away = position;
        notTaken((struct sight){position, now}, *(const unsigned short *)(record + RECORD_DEPTH));
    } else if (now - followed.last.seen >= REACH_TIME) {
        /* After a gap, the next reading could be the background. Discard
         * only the motion evidence, keeping the original hold deadline. */
        followed.steps = followed.reached = 0;
        followed.moving = false;
    }
}
FM_ALIGNED_CALLBACK(FM_FocusTrackingXpp_track, track)

FM_HOOK_BL(af_tracker_call, FM_FocusTrackingXpp_track);
FM_HOOK_ENTRY_ARGS(af_tracking_sensitivity, FM_FocusTrackingXpp_sensitivity);
FM_HOOK_ENTRY_ARGS(af_tracking_speed, FM_FocusTrackingXpp_speed);
FM_HOOK_ENTRY_ARGS(af_tracking_zone, FM_FocusTrackingXpp_zone);
