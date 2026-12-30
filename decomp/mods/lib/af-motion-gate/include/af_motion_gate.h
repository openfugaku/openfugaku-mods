/* Pure arithmetic of the AF-C motion gate: no firmware address, no I/O. */
#ifndef FM_AF_MOTION_GATE_H
#define FM_AF_MOTION_GATE_H

typedef unsigned int FM_u32;
typedef int FM_s32;
typedef unsigned char FM_u8;

#define FM_AF_GATE_DEPTH 4u              /* S, time and id of the last four measured records */
#define FM_AF_GATE_MAX_SPAN_MS 600u      /* the last three records must lie within this */
#define FM_AF_GATE_MIN_LEAD_STEPS 3      /* |v * L| below this removes the correction */
#define FM_AF_GATE_CLOCK_MODULUS 86400000u /* stock millisecond clock wraps after 24 h */
#define FM_AF_GATE_ID_WRAP_TO 300u       /* the record counter wraps 600 -> 300 */

static inline int FM_AfGate_idFollows(FM_u32 previous, FM_u32 next)
{
    if (next == previous + 1u)
        return 1;
    /* The counter wraps 600 -> 300; accept either side of the wrap. */
    return next == FM_AF_GATE_ID_WRAP_TO && (previous == 599u || previous == 600u);
}

typedef struct {
    FM_u32 id;   /* record counter value */
    FM_u32 ms;   /* record +0x44 */
    FM_s32 s;    /* lens_position + defocus */
} FM_AfGateSample;

typedef struct {
    FM_AfGateSample sample[FM_AF_GATE_DEPTH]; /* [0] oldest .. [count - 1] newest */
    FM_u8 count;
} FM_AfGateHistory;

enum {
    FM_AF_GATE_INSUFFICIENT = 0, /* leave stock untouched */
    FM_AF_GATE_KEEP,             /* trustworthy motion: leave stock untouched */
    FM_AF_GATE_ZERO_NOISE,       /* lead under the noise floor: remove the correction */
    FM_AF_GATE_ZERO_SIGN         /* last two displacements disagree: remove the correction */
};

/* Record the newest measured record. The same id replaces the newest sample
 * (the predictor runs several times per record); an id that does not follow
 * the newest one restarts the history. */
void FM_AfGateHistory_push(FM_AfGateHistory *history, FM_u32 id, FM_u32 ms, FM_s32 s);

/* Decide for the newest sample of the history. */
int FM_AfGateHistory_decide(const FM_AfGateHistory *history);

/* Face gate: depth motion of a detected face from its box width. A still face keeps a constant
 * detector box; an approaching face grows it, a receding one shrinks it. */
#define FM_AF_FACE_DEPTH 16u            /* width samples kept */
#define FM_AF_FACE_MIN_AGE_MS 300u      /* compare with a sample at least this old */
#define FM_AF_FACE_MAX_AGE_MS 1000u     /* and at most this old */
#define FM_AF_FACE_CHANGE_PERCENT 6u    /* width change that counts as depth motion */

typedef struct {
    FM_u32 ms;    /* record +0x44 */
    FM_u32 width; /* face box width, detector pixels */
} FM_AfFaceSample;

typedef struct {
    FM_AfFaceSample sample[FM_AF_FACE_DEPTH]; /* [0] oldest .. [count - 1] newest */
    FM_u8 count;
} FM_AfFaceHistory;

enum {
    FM_AF_FACE_STILL = 0,    /* no width change, or no sample of a usable age */
    FM_AF_FACE_APPROACHING,  /* the box grew */
    FM_AF_FACE_RECEDING      /* the box shrank */
};

/* Record a width at a record time. The same time replaces the newest sample; a time more than
 * FM_AF_FACE_MAX_AGE_MS after the newest restarts the history. */
void FM_AfFaceHistory_push(FM_AfFaceHistory *history, FM_u32 ms, FM_u32 width);

/* Depth motion of the newest sample against the newest sample aged MIN..MAX ms. */
int FM_AfFaceHistory_motion(const FM_AfFaceHistory *history);

/* 1 when the stock correction agrees with the face's depth motion: a closer subject has a higher
 * lens position, so an approaching face keeps a positive correction and a receding one a negative. */
int FM_AfFaceGate_keep(int motion, FM_s32 correction);

/* First-rate guard: on the first measured record after an unmeasured one (phase 4, any reason), the
 * stock rate +0xa70 is about the record's defocus over one record interval, a position error read as
 * subject motion, and the velocity chain averages it into the next records' corrections. */
#define FM_AF_PHASE_UNMEASURED 4u

/* 1 when the previous record (id - 1) was unmeasured (phase 4). A pure function of the previous
 * record, so every predictor call for one record id decides the same. */
int FM_AfFirstRate_afterUnmeasured(FM_u8 previous_phase);

/* Half of a stock correction, rounded half away from zero. The stock lead H (+0xa50) is about 1.5
 * times the time to the next exposure, and on the saved rings half the correction predicted the next
 * reading best on both predictor paths. */
FM_s32 FM_AfLead_half(FM_s32 correction);

#endif
