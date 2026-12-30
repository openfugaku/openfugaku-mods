/* The private boundary between camera-state's shared publisher and a
 * platform part. The platform part reads stock; the shared code owns
 * snapshot comparison, validity, the revision and the event. */
#ifndef FM_CAMERA_STATE_PROVIDER_H
#define FM_CAMERA_STATE_PROVIDER_H

#include "../fm_camera_state.h"

/* Supplied by the platform part. */
FM_CameraStateCapabilities FM_CameraStateProvider_capabilities(void);
/* Reads the published fields from stock once stock's own data is usable and
 * returns the valid ones; returns 0 before then. */
unsigned int FM_CameraStateProvider_seed(FM_CameraStateValues *values);
/* A bounded, read-only sample of the fields in `required` that can be read
 * coherently now; returns the valid ones. */
unsigned int FM_CameraStateProvider_sample(unsigned int required, FM_CameraStateValues *values);
/* A full memory barrier between the snapshot and its sequence count, as
 * strong as the processors that read the snapshot need. */
void FM_CameraStateProvider_order(void);

/* Called by the platform part on the UI task, the one writer. */

/* Sets the baseline without a notice when there is none: at activation once
 * stock's data is usable, or, for a runtime install, from stock's value
 * before the first store the platform part hooks. Until a baseline exists,
 * FM_CameraState_read returns the provider's seed at revision 0. */
void FM_CameraState_seed(const FM_CameraStateValues *values, unsigned int valid);
/* Publishes one coherent snapshot. A change of a valid value or of validity
 * advances the revision and emits FM_CameraStateChanged; a duplicate does
 * neither. */
void FM_CameraState_publish(const FM_CameraStateValues *values, unsigned int valid);
/* A commit observed without its values: reread through the provider and
 * notify even when the reread shows no change. */
void FM_CameraState_publishHint(void);
/* Runtime drain: forget the baseline; the next activation seeds again. */
void FM_CameraState_drain(void);

/* Qualified shot signals a platform part observed at once. */
enum FM_CameraStateSignal {
    FM_CAMERA_STATE_SIGNAL_HALF_PRESS = 1u << 0,
    FM_CAMERA_STATE_SIGNAL_EXPOSING = 1u << 1,
    FM_CAMERA_STATE_SIGNAL_SAVING = 1u << 2,
    FM_CAMERA_STATE_SIGNAL_SETTLING = 1u << 3,
    FM_CAMERA_STATE_SIGNAL_ACTIVE = 1u << 4,
};
/* The phase overlapping signals display as: EXPOSING, then SAVING, then
 * HALF_PRESS, then SETTLING; ACTIVE only without a detailed signal. A
 * capture-control value is not a signal: a lingering second-stage value
 * alone never classifies as EXPOSING. */
enum FM_CameraStatePhase FM_CameraState_phase(unsigned int signals);

#endif
