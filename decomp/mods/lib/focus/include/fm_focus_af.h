#ifndef FM_FOCUS_AF_H
#define FM_FOCUS_AF_H

#include "af_math.h"
#include "fm_event.h"

/* Steer single autofocus while a half-press focuses. The body measures phase, decides, and either drives the lens
 * and measures again, finishes, or scans for contrast (fm_focus_scan.h).
 *
 * The events run on the autofocus task, where stock did the work they name; without a subscriber stock's behavior
 * is unchanged. The functions are for their handlers. Positions are in the lens's own units, larger is nearer, and
 * each belongs to a frame: the body's number for the direction the lens approached from. */

/* What a phase measurement was worth. A larger value is a failure too. */
enum FM_FocusAfQuality { FM_FOCUS_AF_VALID, FM_FOCUS_AF_MARGINAL, FM_FOCUS_AF_FAILED };

/* What the body does next. */
enum FM_FocusAfOutcome {
    FM_FOCUS_AF_MEASURE_AGAIN,  /* drive to the target, then measure phase again */
    FM_FOCUS_AF_IN_FOCUS,
    FM_FOCUS_AF_FINAL_DRIVE,    /* drive to the target and finish */
    FM_FOCUS_AF_FALLBACK,       /* the measurement failed: finish at the body's fallback target */
    FM_FOCUS_AF_SCAN            /* scan for contrast */
};

struct FM_FocusAfMeasurement {
    int count;                  /* phase measurements in this half-press */
    unsigned int quality;
    int outcome;
    int position, frame;        /* where the lens was commanded for the measurement */
    int drive_target;           /* the target the outcome drives to */
    int target, target_frame;   /* the target the measurement found, and the frame it is in */
    int target_is_direct;       /* 1: from one central area, in the limits' frame */
    int far_limit, near_limit;  /* this half-press's focus limits, in the limits' frame */
    int has_lines;              /* 1: FM_FocusAf_lines can read the correlation lines */
};
void FM_FocusAf_measurement(struct FM_FocusAfMeasurement *measurement);

/* The four correlation lines of the first area, for the half-press's measurement `index` (from 0) and line group
 * `group` (0 or 1). 0 when that group holds no complete correlation. */
#define FM_FOCUS_AF_LINES 4
int FM_FocusAf_lines(int index, int group, struct af_math_pd_line lines[FM_FOCUS_AF_LINES]);

/* A position moved from `frame` into the focus limits' frame. */
int FM_FocusAf_toLimitFrame(int position, int frame);

/* The body has decided: read the measurement, and change the decision. */
FM_NOTICE_EVENT(FM_FocusAfDecided, FM_EVENT_TASK, "autofocus task", 0, 0);

void FM_FocusAf_driveAndMeasure(int target, int frame);
void FM_FocusAf_setDrive(int target, int frame);
void FM_FocusAf_setDriveTarget(int target);

/* The brightness gate: phase detection runs when the brightness at the autofocus area reaches a threshold, which has
 * a step per aperture range. Answer with the step's value in the body's own units to replace the stored one. */
struct FM_FocusAfGateAsked {
    unsigned int step;          /* 0 to 5 for the steps; another number is another of the gate's values */
    int *value;
    int *answered;
};
FM_EVENT(FM_FocusAfGateAsked, FM_EVENT_TASK, "autofocus task", 0, 0);

/* The gate as it stands for this half-press. Brightnesses are in hundredths of a stop. */
struct FM_FocusAfMeter {
    int brightness, threshold, margin;
    int gate_key, factory_gate; /* the body's number for the step, and its stored value */
    int aperture_bin, baseline, resource, bucket, area_class, item, mode;
};
void FM_FocusAf_meter(struct FM_FocusAfMeter *meter);

/* The body sets this half-press's focus limits and tolerances: before, and after. */
FM_NOTICE_EVENT(FM_FocusAfPreparing, FM_EVENT_TASK, "autofocus task", 0, 0);
FM_NOTICE_EVENT(FM_FocusAfPrepared, FM_EVENT_TASK, "autofocus task", 0, 0);

/* A tolerance or a choice of method the body reads while it focuses. A tolerance is how near the target counts as in
 * focus, in the body's own units: the first after the half-press's first measurement, the next after a drive. */
enum FM_FocusAfInput {
    FM_FOCUS_AF_OTHER_INPUT,
    FM_FOCUS_AF_SCAN_AFTER_MARGINAL,        /* 1: scan for contrast after a marginal measurement */
    FM_FOCUS_AF_SCAN_AFTER_IN_FOCUS,        /* 1: scan for contrast although phase found the subject in focus */
    FM_FOCUS_AF_CENTRAL_FIRST_TOLERANCE,
    FM_FOCUS_AF_CLASS6_FIRST_TOLERANCE,     /* the same area in the body's area class 6 */
    FM_FOCUS_AF_GENERAL_FIRST_TOLERANCE,
    FM_FOCUS_AF_GENERAL_NEXT_TOLERANCE
};
struct FM_FocusAfInputAsked {
    enum FM_FocusAfInput input;
    unsigned int key;           /* the body's own number for the value */
    int *value;
    int *answered;
};
FM_EVENT(FM_FocusAfInputAsked, FM_EVENT_TASK, "autofocus task", 0, 0);
int FM_FocusAf_storedInput(unsigned int key);

#endif
