/* The camera's operating mode and still-shot state, with change notices. */
#ifndef FM_CAMERA_STATE_H
#define FM_CAMERA_STATE_H

#include "fm_event.h"

/* The camera's operating context. Opening the shooting MENU or Q stays REC.
 * OTHER is a known stock mode outside this set; an unavailable mode is a
 * cleared FM_CAMERA_STATE_MODE bit in the snapshot's validity instead. */
enum FM_CameraStateMode {
    FM_CAMERA_STATE_OTHER = 0,
    FM_CAMERA_STATE_REC,
    FM_CAMERA_STATE_PLAYBACK,
    FM_CAMERA_STATE_SETUP_FROM_REC,
    FM_CAMERA_STATE_SETUP_FROM_PLAYBACK,
    FM_CAMERA_STATE_MOVIE_RECORDING,
};

/* A pending mode: none, a qualified destination (pendingMode), or a
 * transition whose destination the provider cannot name. */
enum FM_CameraStatePending {
    FM_CAMERA_STATE_PENDING_NONE = 0,
    FM_CAMERA_STATE_PENDING_KNOWN,
    FM_CAMERA_STATE_PENDING_UNKNOWN,
};

/* The recording program, also during movie standby. MOVIE does not assert
 * that a movie is recording. */
enum FM_CameraStateSelection {
    FM_CAMERA_STATE_STILL = 0,
    FM_CAMERA_STATE_MOVIE,
};

/* Where detailed signals overlap the display priority is EXPOSING, then
 * SAVING, then HALF_PRESS, then SETTLING. ACTIVE is activity stock proves
 * without finer detail. */
enum FM_CameraStatePhase {
    FM_CAMERA_STATE_IDLE = 0,
    FM_CAMERA_STATE_HALF_PRESS,
    FM_CAMERA_STATE_EXPOSING,
    FM_CAMERA_STATE_SAVING,
    FM_CAMERA_STATE_SETTLING,
    FM_CAMERA_STATE_ACTIVE,
};

/* The decoded stock capture-control value, which can linger. */
enum FM_CameraStateControl {
    FM_CAMERA_STATE_CONTROL_NONE = 0,
    FM_CAMERA_STATE_CONTROL_HALF_PRESS,
    FM_CAMERA_STATE_CONTROL_SECOND_STAGE,
    FM_CAMERA_STATE_CONTROL_OTHER,
};

/* One bit per field. Validity, capability and coverage masks share them. */
enum FM_CameraStateField {
    FM_CAMERA_STATE_MODE = 1u << 0,
    FM_CAMERA_STATE_PENDING = 1u << 1,
    FM_CAMERA_STATE_SELECTION = 1u << 2,
    FM_CAMERA_STATE_PHASE = 1u << 3,
    FM_CAMERA_STATE_REC_IDLE = 1u << 4,
    FM_CAMERA_STATE_CONTROLLER_IDLE = 1u << 5,
    FM_CAMERA_STATE_CONTROL = 1u << 6,
    FM_CAMERA_STATE_CAPTURE_ACTIVE = 1u << 7,
    FM_CAMERA_STATE_CAPTURE_INHIBIT = 1u << 8,
    FM_CAMERA_STATE_RAW_TRANSFER = 1u << 9,
    FM_CAMERA_STATE_STILL_CHAIN = 1u << 10,
    FM_CAMERA_STATE_REMOTE_HALF_PRESS = 1u << 11,
    FM_CAMERA_STATE_FIELDS = (1u << 12) - 1u,
};

/* A field's value means something only while its validity bit is set. */
typedef struct FM_CameraStateValues {
    unsigned char mode;             /* enum FM_CameraStateMode */
    unsigned char pending;          /* enum FM_CameraStatePending */
    unsigned char pendingMode;      /* enum FM_CameraStateMode, with PENDING_KNOWN */
    unsigned char selection;        /* enum FM_CameraStateSelection */
    unsigned char phase;            /* enum FM_CameraStatePhase */
    unsigned char control;          /* enum FM_CameraStateControl */
    unsigned char recIdle;          /* stock's REC transition idle; 0 outside REC */
    unsigned char controllerIdle;   /* the shooting controller idle (C_REC) */
    unsigned char captureActive;    /* control activity corrected by the hold witness */
    unsigned char captureInhibit;
    unsigned char rawTransfer;
    unsigned char stillChain;
    unsigned char remoteHalfPress;  /* a remote is holding half-press now */
} FM_CameraStateValues;

/* What the selected build can supply, by field bit. */
typedef struct FM_CameraStateCapabilities {
    unsigned int readable;          /* fields some read can return valid */
    unsigned int covered;           /* fields with a qualified publisher for every edge */
    unsigned int guard;             /* fields FM_CameraState_sample can establish */
    unsigned int phases;            /* 1u << each FM_CameraStatePhase reported */
    unsigned int remoteHalfPress;   /* the body reports remote half-press at all */
} FM_CameraStateCapabilities;

/* The last published state. The revision is an equality token for one
 * activation: compare it with an earlier read to see whether anything was
 * published since, including a return to an earlier value. */
typedef struct FM_CameraStateSnapshot {
    FM_CameraStateValues values;
    unsigned int valid;
    unsigned int revision;
} FM_CameraStateSnapshot;

/* A live, bounded, read-only sample with its own validity and no revision. */
typedef struct FM_CameraStateSample {
    FM_CameraStateValues values;
    unsigned int valid;
} FM_CameraStateSample;

FM_CameraStateCapabilities FM_CameraState_capabilities(void);
FM_CameraStateSnapshot FM_CameraState_read(void);
/* Samples the fields in `required` at the point of use. It updates no
 * timer, counter, notice or revision; a guard defers when a required field
 * comes back invalid. */
FM_CameraStateSample FM_CameraState_sample(unsigned int required);

/* The published mode (enum FM_CameraStateMode), or -1 while it is
 * unavailable. */
static inline int FM_CameraState_mode(void)
{
    FM_CameraStateSnapshot snap = FM_CameraState_read();
    return snap.valid & FM_CAMERA_STATE_MODE ? (int)snap.values.mode : -1;
}

/* Stock's REC transition idle now; false while it is unknown. A live
 * sample: some bodies change the transition without a hooked store, so the
 * published snapshot can hold an earlier value. */
static inline int FM_CameraState_recIdle(void)
{
    FM_CameraStateSample sample = FM_CameraState_sample(FM_CAMERA_STATE_REC_IDLE);
    return (sample.valid & FM_CAMERA_STATE_REC_IDLE) && sample.values.recIdle;
}

/* REC, PLAYBACK or SET-UP: stock's UI is in one of its normal modes. */
static inline int FM_CameraState_normalMode(int mode)
{
    return mode >= FM_CAMERA_STATE_REC && mode <= FM_CAMERA_STATE_SETUP_FROM_PLAYBACK;
}

static inline int FM_CameraState_setupMode(int mode)
{
    return mode == FM_CAMERA_STATE_SETUP_FROM_REC || mode == FM_CAMERA_STATE_SETUP_FROM_PLAYBACK;
}

/* Delivered on the UI task after a new snapshot is published. */
FM_STATE_EVENT(FM_CameraStateChanged, FM_EVENT_TASK, "emitter locks", FM_EVENT_MAY_SCHEDULE, 0,
               FM_CameraState_read);

#endif
