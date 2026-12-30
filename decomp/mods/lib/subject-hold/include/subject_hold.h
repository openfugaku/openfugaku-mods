/* Which AF square to follow, for AF-C with an area of many squares and no detected subject.
 *
 * Stock scores all squares anew for every AF record, so the winner keeps changing. This chooses a thing once, in front of the background and close to the
 * middle, and then stays at its distance and place: over dropouts, over something passing in front, and along with a turning camera.
 *
 * Pure: the caller fills a frame from the camera's record, asks for the square, lets stock take it, and reports the distance that came of it. The caller
 * owns the state; all zero is a valid start. Distances are in lens steps, larger = nearer. */
#ifndef FM_SUBJECT_HOLD_H
#define FM_SUBJECT_HOLD_H

#include <stdint.h>

#define FM_SUBJECT_HOLD_SQUARES    117u
#define FM_SUBJECT_HOLD_REMEMBERED 5u      /* distances of the last half-presses */
#define FM_SUBJECT_HOLD_LIT        12u     /* squares shown at most */
#define FM_SUBJECT_HOLD_CLOSE      0x100u  /* in a place: the squares lie close together; low 4 bits + 8 = moved right, next 4 down, in squares */

enum { FM_SUBJECT_HOLD_OFF, FM_SUBJECT_HOLD_STICKY, FM_SUBJECT_HOLD_VERY_STICKY };

/* One AF record, as the camera measured it. */
struct FM_SubjectHoldFrame {
    uint32_t active;                /* AF-C with a zone of squares is on */
    uint32_t fits;                  /* the record is an ordinary one without a detected subject */
    uint32_t mode;                  /* FM_SUBJECT_HOLD_OFF .. */
    uint32_t time;                  /* ms */
    uint32_t count, cols, rows;     /* of the squares, row by row */
    uint32_t stock;                 /* the square stock chose; count or more = none */
    uint32_t focal;                 /* 0.01 mm */
    uint32_t place;                 /* where the squares lay: 0 = spread over the box, else see FM_SUBJECT_HOLD_CLOSE */
    uint32_t pitch[2];              /* from square to square, spread and close: 1/1000 half cells, low 16 bits across, high down */
    uint32_t reach;                 /* how far close squares may move: low 8 bits right, next 8 down, bit 16 = this size can do it */
    uint32_t turn_known;            /* the gyro was read */
    int32_t turn[2];                /* its rates: up/down, right/left; 0 = still */
    int32_t lens, scale;            /* the lens position; the step scale, 1 to 64 */
    uint16_t seq;                   /* number of the record in this half-press */
    uint8_t order[118];             /* the squares in stock's order */
    uint8_t usable[118];            /* it measured something */
    int16_t distance[118];          /* what it measured */
    uint8_t strength[117];          /* of its 48 samples, how many agree */
    int16_t sampled[117];           /* the distance those samples give; far from distance[] = they are of another frame */
    uint8_t part_count[117][8];     /* its 8 strips from top to bottom, up to 6 readings each */
    int16_t part[117][8][6];
};

/* What stock is given. */
struct FM_SubjectHoldChoice {
    uint32_t square;
    uint32_t carries;               /* the square stands in for one that measures nothing: give it this distance */
    int32_t distance;
};

/* From choose() to learn(). */
struct FM_SubjectHoldTurn {
    uint32_t chosen, use, act, own, place, again, slid, have, fresh, mode, wait, may_return, quick, felt, was_square, dt;
    int32_t mx, my, with_x, with_y;
};

/* The lock's own; the caller only stores it. */
struct FM_SubjectHold {
    struct {
        uint32_t on, time, misses, votes;
        int32_t target, speed;              /* steps; steps per second */
        uint16_t seq;
        int32_t from_out;                   /* how far out it was when chosen, see out() */
        uint32_t edge, leaving;              /* records at the edge or turned away from; choosing again because of that */
        int32_t left_target;                /* the distance it left */
        int32_t pan_x, pan_y;               /* how far the picture slid since the square was chosen, in squares */
        int32_t quick_x, quick_y;           /* the same from single records, since far[] was taken */
        uint32_t pan_age;                    /* records since then, NONE = not yet */
        int32_t last_move; uint32_t trend;       /* the distance changes the same way for that many records */
        uint32_t ref_square, ref_age;        /* ref[]: the distances some records ago, where the lock was then */
        uint32_t rows, cols, square, picks, front; /* where: grid columns, last square; records of choosing so far (0 = done) */
        uint32_t lost_at;                    /* where it was then, or NONE: from the middle */
        uint32_t lost;                       /* choosing again after a loss, not after a half-press */
        uint32_t moved;                      /* records since the square began to show something else, 0 = it does not */
        int32_t pan_fx, pan_fy;             /* the same as pan_x, pan_y in 1/256 squares, from the gyro */
        int32_t fx, fy;                     /* where the subject is from the middle of its square, 1/256 squares */
        int32_t vx, vy;                     /* how fast the picture moves, 1/256 squares per second */
        uint32_t out, out_time;              /* a turn took it out of the box, since then; the gyro still knows where it is */
        uint32_t flowing;                    /* on its way to the middle */
        int32_t flow_at;                    /* the distance it was chosen at, see flow() */
        int32_t firm_at;                    /* its distance, slowly: what it was before a turn */
        uint32_t lost_time;                  /* when it let go */
        uint32_t lit;                        /* the square given to stock */
        uint32_t home, since;                /* the square before it moved, records away from it: a dropout ends there again */
        uint32_t place, regrid;              /* where the squares lay for this record (0 = spread, else FM_SUBJECT_HOLD_CLOSE); 1 = other spacing than before */
        uint32_t seen_through;               /* see through() */
        uint32_t looks; int32_t look_at;         /* see glimpse(); records on the way there, LOOK_FOR = done */
        uint32_t zoom; int32_t look_lens;        /* the focal length of held[]; where the lens was in the record before, on the way to a look */
        uint32_t look_more, waits;           /* it fell short and goes on; records waited for the squares to spread */
        int32_t held[FM_SUBJECT_HOLD_REMEMBERED]; uint32_t helds;      /* the distances held in the last half-presses, the latest first, each thing once */
        uint32_t again; int32_t not_this;        /* a half-press right after another one, and the distance that one had */
        uint32_t aim;                        /* where they should lie for the next one */
        uint32_t calm;                       /* records in a row in which it was where it should be */
        struct { uint32_t on, seen, off, bar, wide, sure, never; int32_t l, r, t, b, lean, leans; } box; /* a plain thing between its two edges, see find_box() */
        uint32_t spread_until, spread_bad;   /* not drawn together before that time; how often that lost the subject in this half-press */
    } k;
    struct FM_SubjectHoldTurn now;
    struct { uint32_t time, on; int32_t rate[2], zero[2]; } g; /* gyro: the last record's; what the sensor says when still, x 64 */
    uint32_t pitch[2], reach;
    uint8_t strength[117];
    uint32_t strength_known, strips_known, weak_too;
    int16_t strip[117][8];          /* the middle reading of each strip */
    int16_t near_at[117];           /* the nearest run of strips clearly in front of the square's own distance */
    uint8_t near_len[117], near_for[117]; /* its strips; records before in which it was the same */
    int32_t f_back, f_range, f_top; /* what first() found: background, range, points of its choice */
    uint8_t solid[117];             /* its own distance is in strips one below the other */
    int16_t same_at[117];           /* each square's last reading, and how many before it in a row were the same */
    uint8_t same_for[117];
    int32_t lift[13];               /* a table: how much nearer it is in this row */
    int16_t ref[117], seen_now[117], recent[3][117], calm[117], far[117]; /* calm: middle of the last three */
    uint32_t pan_slot;
    uint8_t group[25], shown[25], own_off; /* the 5 x 5 around the lock: on the subject; lit; its own square measures something else */
    uint8_t behind_it[117];         /* > 0: measured something else in the last 3 records */
    uint32_t old_at[117];           /* for each new square the old one that lay there */
};

/* The square for this record. 0 = stock's own choice stands and nothing is held. */
int FM_SubjectHold_choose(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, struct FM_SubjectHoldChoice *choice);
/* After stock took that square: the distance it made of it, and whether it accepted it. 1 = the lens should go there. Then
 * FM_SubjectHold_place() says where the squares should lie for the next record. */
int FM_SubjectHold_learn(struct FM_SubjectHold *h, const struct FM_SubjectHoldFrame *f, int32_t got, uint32_t accepted);
static inline uint32_t FM_SubjectHold_place(const struct FM_SubjectHold *h) { return h->k.aim; }

/* The squares to light, the lock's own first. at: where the caller's grid has the square given to stock (13 x 9). 0 = leave stock's. */
uint32_t FM_SubjectHold_lit(const struct FM_SubjectHold *h, uint32_t mode, const uint32_t at[2], uint32_t squares[FM_SUBJECT_HOLD_LIT][2]);
/* Stock adds a guess of the subject's movement; after a change of subject it takes the jump for one. 1 = farther than the lock saw it move. */
int FM_SubjectHold_refusesGuess(const struct FM_SubjectHold *h, uint32_t mode, uint32_t time, int32_t guess, int32_t scale);
/* Between half-presses: what the gyro says, to learn its offset. */
void FM_SubjectHold_rest(struct FM_SubjectHold *h, const int32_t turn[2]);

#endif
