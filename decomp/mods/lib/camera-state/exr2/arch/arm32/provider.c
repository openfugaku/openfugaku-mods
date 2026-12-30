/* EXR II camera-state provider. The mode is the word at frame_policy +
 * camera_mode_offset; REC transition idle is the record transition machine's
 * halfword at record_transition_state + camera_record_transition_offset
 * (X70 machine 24, 0x30), at zero, on bodies with that machine
 * (camera_record_transition). The mode commit publishes from its first call
 * to ui_frame_reset_bit_selection, which follows the store on every body.
 * With camera_mode_store_coverage, hooks.S also replaces the other located
 * stores (three mode stores, the machine-24 reset, nine action stores and the
 * dispatcher's indexed store). Each hook performs the store and reports
 * the old and new value on the UI task (NOTES.md). */
#include "x70mod.h"
#include "camera_state_exr2_target.generated.h"
#include "fm_event.h"
#include <string.h>
#include "../../../include/target/fm_camera_state_provider.h"
#include "fm_camera_state_exr2_controller.h"

extern volatile unsigned char frame_policy[];
extern volatile unsigned char record_transition_state[];

static unsigned int mode_word(void)
{
    return *(volatile unsigned int *)(frame_policy + CAMERA_STATE_EXR2_CAMERA_MODE_OFFSET);
}

/* ui_commit_pending_frame_mode copies the current mode to the next word
 * (camera_previous_mode_offset) before it stores the pending one, on every
 * EXR II body. */
static unsigned int previous_mode_word(void)
{
    return *(volatile unsigned int *)(frame_policy + CAMERA_STATE_EXR2_CAMERA_PREVIOUS_MODE_OFFSET);
}

static unsigned int record_transition(void)
{
    if (!CAMERA_STATE_EXR2_CAMERA_RECORD_TRANSITION) return 1;
    return *(volatile unsigned short *)(record_transition_state + CAMERA_STATE_EXR2_CAMERA_RECORD_TRANSITION_OFFSET);
}

/* Stock modes count up from the body's REC value (X70 generation 3, X20 2):
 * REC (the shooting menu too), playback, SET-UP from REC, SET-UP from
 * playback. 0 is the word before the UI initializes it. A body without a REC
 * transition machine reports the mode alone. */
#define REC_IDLE_FIELD (CAMERA_STATE_EXR2_CAMERA_RECORD_TRANSITION ? FM_CAMERA_STATE_REC_IDLE : 0u)
static unsigned int decode(unsigned int stock, unsigned int transition, FM_CameraStateValues *values)
{
    if (stock == 0) return 0;
    switch (stock - CAMERA_STATE_EXR2_CAMERA_REC_MODE) {
    case 0: values->mode = FM_CAMERA_STATE_REC; break;
    case 1: values->mode = FM_CAMERA_STATE_PLAYBACK; break;
    case 2: values->mode = FM_CAMERA_STATE_SETUP_FROM_REC; break;
    case 3: values->mode = FM_CAMERA_STATE_SETUP_FROM_PLAYBACK; break;
    default: values->mode = FM_CAMERA_STATE_OTHER; break;
    }
    values->recIdle = CAMERA_STATE_EXR2_CAMERA_RECORD_TRANSITION
        && values->mode == FM_CAMERA_STATE_REC && transition == 0;
    return FM_CAMERA_STATE_MODE | REC_IDLE_FIELD;
}

FM_EVENT_DEFINE(FM_CameraStateExr2ControllerAsked)

/* A sample alone: its stores are not hooked, so it is never published. */
static unsigned int controller(FM_CameraStateValues *values)
{
    int known = 0, idle = 0;
    FM_CameraStateExr2ControllerAsked_emit(&(struct FM_CameraStateExr2ControllerAsked){&known, &idle});
    values->controllerIdle = idle != 0;
    return known ? FM_CAMERA_STATE_CONTROLLER_IDLE : 0;
}

FM_CameraStateCapabilities FM_CameraStateProvider_capabilities(void)
{
    FM_CameraStateCapabilities caps = {0};
    FM_CameraStateValues ignored = {0};
    caps.readable = FM_CAMERA_STATE_MODE | REC_IDLE_FIELD | controller(&ignored);
    caps.covered = CAMERA_STATE_EXR2_CAMERA_MODE_STORE_COVERAGE
        ? FM_CAMERA_STATE_MODE | REC_IDLE_FIELD : 0;
    caps.guard = caps.readable;
    return caps;
}

/* The mode alone: an unseeded read can come from a startup hook (CLARITY's
 * EXIF tag), before the main unit that holds record_transition_state is
 * loaded. REC idle is a live sample, never taken from a seed. */
unsigned int FM_CameraStateProvider_seed(FM_CameraStateValues *values)
{
    return decode(mode_word(), 1, values) & FM_CAMERA_STATE_MODE;
}

unsigned int FM_CameraStateProvider_sample(unsigned int required, FM_CameraStateValues *values)
{
    unsigned int valid = decode(mode_word(), record_transition(), values);
    if (required & FM_CAMERA_STATE_CONTROLLER_IDLE)
        valid |= controller(values);
    return valid & required;
}

void FM_CameraStateProvider_order(void)
{
    __sync_synchronize();
}

/* On the UI task, after a hooked store. A runtime install takes stock's
 * value before the store as its baseline, so the first store after it
 * compares with what stock showed before. */
void FM_CameraStateExr2_modeStored(unsigned int previous, unsigned int current)
{
    FM_CameraStateValues before = {0}, after = {0};
    unsigned int transition = record_transition();
    unsigned int was = decode(previous, transition, &before), now = decode(current, transition, &after);
    if (was) FM_CameraState_seed(&before, was);
    FM_CameraState_publish(&after, now);
}

void FM_CameraStateExr2_transitionStored(unsigned int previous, unsigned int current)
{
    FM_CameraStateValues before = {0}, after = {0};
    unsigned int mode = mode_word();
    unsigned int was = decode(mode, previous, &before), now = decode(mode, current, &after);
    if (was) FM_CameraState_seed(&before, was);
    FM_CameraState_publish(&after, now);
}

extern void ui_commit_pending_frame_mode(void);
extern void ui_frame_reset_bit_selection(void);

/* The commit has stored the pending mode and cleared it; publish, then run
 * the stock call this hook replaced. */
static void mode_committed(void)
{
    FM_CameraStateExr2_modeStored(previous_mode_word(), mode_word());
    ui_frame_reset_bit_selection();
}
FM_HOOK_CALL(ui_commit_pending_frame_mode, ui_frame_reset_bit_selection, 1, mode_committed, FM_PHASE_MAIN);
