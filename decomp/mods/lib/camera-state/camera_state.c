#include "target/fm_camera_state_provider.h"
#include <string.h>

FM_NOTICE_EVENT_DEFINE(FM_CameraStateChanged);

/* One writer, the UI task, publishes under a sequence count; readers on any
 * task retry until they copy a snapshot no publication overlapped. The
 * platform part orders the accesses for its processor. */
#define CAMERA_STATE_BARRIER() FM_CameraStateProvider_order()

static struct {
    volatile unsigned int sequence;     /* odd while a publication writes */
    unsigned int seeded;                /* a baseline exists in this activation */
    FM_CameraStateSnapshot snapshot;
} state;

static void normalize(FM_CameraStateValues *out, const FM_CameraStateValues *values, unsigned int valid)
{
    *out = (FM_CameraStateValues){0};
    if (valid & FM_CAMERA_STATE_MODE) out->mode = values->mode;
    if (valid & FM_CAMERA_STATE_PENDING) {
        out->pending = values->pending;
        if (values->pending == FM_CAMERA_STATE_PENDING_KNOWN) out->pendingMode = values->pendingMode;
    }
    if (valid & FM_CAMERA_STATE_SELECTION) out->selection = values->selection;
    if (valid & FM_CAMERA_STATE_PHASE) out->phase = values->phase;
    if (valid & FM_CAMERA_STATE_REC_IDLE) out->recIdle = values->recIdle != 0;
    if (valid & FM_CAMERA_STATE_CONTROLLER_IDLE) out->controllerIdle = values->controllerIdle != 0;
    if (valid & FM_CAMERA_STATE_CONTROL) out->control = values->control;
    if (valid & FM_CAMERA_STATE_CAPTURE_ACTIVE) out->captureActive = values->captureActive != 0;
    if (valid & FM_CAMERA_STATE_CAPTURE_INHIBIT) out->captureInhibit = values->captureInhibit != 0;
    if (valid & FM_CAMERA_STATE_RAW_TRANSFER) out->rawTransfer = values->rawTransfer != 0;
    if (valid & FM_CAMERA_STATE_STILL_CHAIN) out->stillChain = values->stillChain != 0;
    if (valid & FM_CAMERA_STATE_REMOTE_HALF_PRESS) out->remoteHalfPress = values->remoteHalfPress != 0;
}

static int same(const FM_CameraStateValues *a, const FM_CameraStateValues *b)
{
    return a->mode == b->mode && a->pending == b->pending && a->pendingMode == b->pendingMode &&
           a->selection == b->selection && a->phase == b->phase && a->control == b->control &&
           a->recIdle == b->recIdle && a->controllerIdle == b->controllerIdle &&
           a->captureActive == b->captureActive && a->captureInhibit == b->captureInhibit &&
           a->rawTransfer == b->rawTransfer && a->stillChain == b->stillChain &&
           a->remoteHalfPress == b->remoteHalfPress;
}

static void store(const FM_CameraStateValues *values, unsigned int valid, unsigned int revision)
{
    state.sequence = state.sequence + 1u;
    CAMERA_STATE_BARRIER();
    state.snapshot.values = *values;
    state.snapshot.valid = valid;
    state.snapshot.revision = revision;
    state.seeded = 1;
    CAMERA_STATE_BARRIER();
    state.sequence = state.sequence + 1u;
}

FM_CameraStateCapabilities FM_CameraState_capabilities(void)
{
    FM_CameraStateCapabilities caps = FM_CameraStateProvider_capabilities();
    caps.readable &= FM_CAMERA_STATE_FIELDS;
    caps.covered &= caps.readable;
    caps.guard &= caps.readable;
    return caps;
}

/* Readers never write: only the UI task publishes. Until the platform part
 * sets a baseline, a read returns stock's current values at revision 0, or
 * nothing valid before stock's data is usable. */
FM_CameraStateSnapshot FM_CameraState_read(void)
{
    FM_CameraStateSnapshot copy;
    unsigned int before;
    if (!state.seeded) {
        FM_CameraStateValues values = {0};
        unsigned int valid = FM_CameraStateProvider_seed(&values) & FM_CAMERA_STATE_FIELDS;
        normalize(&copy.values, &values, valid);
        copy.valid = valid;
        copy.revision = 0;
        if (!state.seeded) return copy;
    }
    do {
        before = state.sequence;
        CAMERA_STATE_BARRIER();
        copy = state.snapshot;
        CAMERA_STATE_BARRIER();
    } while ((before & 1u) || before != state.sequence);
    return copy;
}

FM_CameraStateSample FM_CameraState_sample(unsigned int required)
{
    FM_CameraStateSample sample;
    FM_CameraStateValues values = {0};
    unsigned int valid = FM_CameraStateProvider_sample(required & FM_CAMERA_STATE_FIELDS, &values);
    valid &= required & FM_CAMERA_STATE_FIELDS;
    normalize(&sample.values, &values, valid);
    sample.valid = valid;
    return sample;
}

void FM_CameraState_seed(const FM_CameraStateValues *values, unsigned int valid)
{
    FM_CameraStateValues normal;
    if (state.seeded) return;
    valid &= FM_CAMERA_STATE_FIELDS;
    normalize(&normal, values, valid);
    store(&normal, valid, state.snapshot.revision);
}

/* A store whose state has nothing valid yet (a transition before the UI
 * initializes the mode) sets no baseline: reads keep taking stock's values. */
void FM_CameraState_publish(const FM_CameraStateValues *values, unsigned int valid)
{
    FM_CameraStateValues normal;
    valid &= FM_CAMERA_STATE_FIELDS;
    if (!valid && !state.seeded) return;
    normalize(&normal, values, valid);
    if (state.seeded && valid == state.snapshot.valid && same(&normal, &state.snapshot.values)) return;
    store(&normal, valid, state.snapshot.revision + 1u);
    FM_CameraStateChanged_emit();
}

void FM_CameraState_publishHint(void)
{
    FM_CameraStateValues values = {0}, normal;
    unsigned int valid = FM_CameraStateProvider_seed(&values) & FM_CAMERA_STATE_FIELDS;
    normalize(&normal, &values, valid);
    store(&normal, valid, state.snapshot.revision + 1u);
    FM_CameraStateChanged_emit();
}

enum FM_CameraStatePhase FM_CameraState_phase(unsigned int signals)
{
    if (signals & FM_CAMERA_STATE_SIGNAL_EXPOSING) return FM_CAMERA_STATE_EXPOSING;
    if (signals & FM_CAMERA_STATE_SIGNAL_SAVING) return FM_CAMERA_STATE_SAVING;
    if (signals & FM_CAMERA_STATE_SIGNAL_HALF_PRESS) return FM_CAMERA_STATE_HALF_PRESS;
    if (signals & FM_CAMERA_STATE_SIGNAL_SETTLING) return FM_CAMERA_STATE_SETTLING;
    if (signals & FM_CAMERA_STATE_SIGNAL_ACTIVE) return FM_CAMERA_STATE_ACTIVE;
    return FM_CAMERA_STATE_IDLE;
}

void FM_CameraState_drain(void)
{
    state.sequence = state.sequence + 1u;
    CAMERA_STATE_BARRIER();
    state.seeded = 0;
    state.snapshot = (FM_CameraStateSnapshot){0};
    CAMERA_STATE_BARRIER();
    state.sequence = state.sequence + 1u;
}
