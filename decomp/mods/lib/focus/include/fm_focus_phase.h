#ifndef FM_FOCUS_PHASE_H
#define FM_FOCUS_PHASE_H

#include "fm_event.h"

/* Measure phase again from more exposures or with other arithmetic, before single autofocus sees the result.
 *
 * A measurement correlates up to two line groups (A is 0, B is 1; sets of groups are bit masks) and combines them. The
 * events run on the phase detection task, where stock did the work they name; without a subscriber stock's behavior
 * is unchanged. The functions are for their handlers. */

#define FM_FOCUS_PHASE_SAMPLES 41       /* samples of a complete correlation */
#define FM_FOCUS_PHASE_JOBS 8           /* sensor readings that make up one group */

/* A complete exposure for phase detection arrived. Take it to count it: only a counted one can be used below. The
 * storage is the body's own number, for diagnostics. */
FM_NOTICE_EVENT(FM_FocusPhaseExposed, FM_EVENT_TASK, "capture processing", 0, 0);
struct FM_FocusPhaseExposure {
    unsigned int count, storage;
};
void FM_FocusPhase_takeExposure(struct FM_FocusPhaseExposure *exposure);

/* A measurement starts. */
struct FM_FocusPhaseStarting {
    int count;                  /* phase measurements the half-press already has */
    int half_press;             /* 1: for single autofocus's half-press */
    int described;              /* 1: the body holds a description of the areas; without one the rest is 0 */
    int point;                  /* 1: the areas belong to one focus point */
    int groups_known;           /* 1: group A, B or both; 0: another arrangement */
    int areas;
    int stops_at_first;         /* 1: the body stops at the first area that fails */
};
FM_EVENT(FM_FocusPhaseStarting, FM_EVENT_TASK, "phase detection task", 0, 0);

/* A group's sensor readings are complete, before stock evaluates them. */
struct FM_FocusPhaseGroupRead {
    int recording;              /* 1: FM_FocusPhase_record is in effect; the rest is for it */
    unsigned int jobs, samples;
    int same_exposure;          /* 1: no exposure has been counted since recording began */
};
FM_EVENT(FM_FocusPhaseGroupRead, FM_EVENT_TASK, "phase detection task", 0, 0);

/* Repeating a measurement: record it from FM_FocusPhaseStarting, and each group from FM_FocusPhaseGroupRead. */
int FM_FocusPhase_exposureOwed(void);   /* 1: an exposure asked for earlier has yet to be returned */
void FM_FocusPhase_record(void);
void FM_FocusPhase_recordGroup(void);
void FM_FocusPhase_stopRecording(void);

/* A recorded measurement has its result. A handler may repeat it with the functions below, and blocks the phase
 * detection task while it does. */
#define FM_FOCUS_PHASE_MOVED 0x200U     /* flags: the subject moved */
#define FM_FOCUS_PHASE_UNCLEAR 0x104U   /* flags: low contrast, or too few valid lines */
struct FM_FocusPhaseCombined {
    unsigned int quality;       /* enum FM_FocusAfQuality */
    unsigned int flags;
    unsigned int group;         /* the group stock chose */
    int defocus;                /* its distance from the measured position; 0 when that group was not recorded */
    unsigned int recorded;      /* the groups recorded */
    unsigned int asked;         /* the groups the measurement asked for */
    int asked_both;             /* 1: it goes on to group B only when A fails */
};
FM_EVENT(FM_FocusPhaseCombined, FM_EVENT_TASK, "phase detection task", FM_EVENT_MAY_BLOCK, 0);

enum FM_FocusPhaseStatus {
    FM_FOCUS_PHASE_OK,
    FM_FOCUS_PHASE_NO_EXPOSURE, /* none arrived in time */
    FM_FOCUS_PHASE_CHANGED,     /* another geometry, or an exposure that is not the one expected */
    FM_FOCUS_PHASE_LATE,        /* the sensor readings did not finish in time */
    FM_FOCUS_PHASE_RANGE        /* a sum does not fit */
};
/* Keep the measurement as it is, and allow `budget_ms` for all that follows. */
void FM_FocusPhase_startRepeat(unsigned int budget_ms);
unsigned int FM_FocusPhase_repeatTime(void);    /* milliseconds since then */
/* Expose once more with the lens where it is. */
enum FM_FocusPhaseStatus FM_FocusPhase_expose(void);
/* Prepare the new exposure for FM_FocusPhase_addGroup. */
enum FM_FocusPhaseStatus FM_FocusPhase_prepare(void);
/* Add the new exposure to the group's sums and evaluate them; `exposures` counts it and the first. */
enum FM_FocusPhaseStatus FM_FocusPhase_addGroup(unsigned int group, unsigned int exposures);
/* Combine the groups again as asked, or from group A alone. Returns the new quality. */
unsigned int FM_FocusPhase_combine(int only_a);
/* Put back what FM_FocusPhase_startRepeat kept. */
void FM_FocusPhase_restore(void);

/* A group's own result. */
struct FM_FocusPhaseGroup {
    unsigned int quality;       /* enum FM_FocusAfQuality */
    unsigned int valid_lines;
    unsigned int flags;         /* the group's failure flags */
    int defocus;
};
void FM_FocusPhase_group(unsigned int group, struct FM_FocusPhaseGroup *result);

/* Evaluating a half-press's first measurement again with the X-E2's phase arithmetic (af_math.h), which finds
 * a minimum where stock's rejects the curve. The body keeps the sensor readings, not the result; nothing here changes
 * stock's own evaluation. */
int FM_FocusPhase_keep(void);                   /* from FM_FocusPhaseStarting: 1 when the body can keep it */
unsigned int FM_FocusPhase_keepGroup(void);     /* from FM_FocusPhaseGroupRead: the groups kept, 0 if this is not */
/* When autofocus has decided: 1 when what was kept is still the measurement it decided on. It can be used once. */
int FM_FocusPhase_useKept(void);
/* Evaluate one group of it. 0 when that group was not kept. */
int FM_FocusPhase_evaluateKept(unsigned int group, struct FM_FocusPhaseGroup *result);

#endif
