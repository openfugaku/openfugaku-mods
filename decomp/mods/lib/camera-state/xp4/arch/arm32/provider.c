/* X-Processor 4 camera-state provider. frame_policy + camera_mode_offset
 * (X-T30 2.01: 0x1108) is the one-byte ui_mode; the two bytes after it are
 * the previous and pending modes ui_commit_pending_frame_mode rotates, so a
 * word read would fold three modes into one. Machine 24's record transition
 * halfword is record_transition_state[24]: 0 is idle and 1/2/3/7 are the
 * record work states its action handlers write. hooks.S replaces the commit
 * store only, so the mode has commit notices without complete coverage and
 * REC idle is read live (NOTES.md). */
#include "x70mod.h"
#include "camera_state_xp4_target.generated.h"
#include "fm_event.h"
#include <string.h>
#include "../../../include/target/fm_camera_state_provider.h"

extern volatile unsigned char frame_policy[];
extern volatile unsigned short record_transition_state[];

static unsigned int machine24(void)
{
    return record_transition_state[24];
}

/* REC 3 (the shooting menu too), playback 4, SET-UP 5 from REC and 6 from
 * playback. 0 is the byte before the UI initializes it. */
static unsigned int decode(unsigned int stock, unsigned int transition, FM_CameraStateValues *values)
{
    switch (stock) {
    case 0: return 0;
    case 3: values->mode = FM_CAMERA_STATE_REC; break;
    case 4: values->mode = FM_CAMERA_STATE_PLAYBACK; break;
    case 5: values->mode = FM_CAMERA_STATE_SETUP_FROM_REC; break;
    case 6: values->mode = FM_CAMERA_STATE_SETUP_FROM_PLAYBACK; break;
    default: values->mode = FM_CAMERA_STATE_OTHER; break;
    }
    values->recIdle = values->mode == FM_CAMERA_STATE_REC && transition == 0;
    return FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE;
}

static unsigned int mode_byte(void)
{
    return frame_policy[CAMERA_STATE_XP4_CAMERA_MODE_OFFSET];
}

FM_CameraStateCapabilities FM_CameraStateProvider_capabilities(void)
{
    FM_CameraStateCapabilities caps = {0};
    caps.readable = FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE;
    caps.guard = FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE;
    return caps;
}

unsigned int FM_CameraStateProvider_seed(FM_CameraStateValues *values)
{
    return decode(mode_byte(), machine24(), values);
}

unsigned int FM_CameraStateProvider_sample(unsigned int required, FM_CameraStateValues *values)
{
    return decode(mode_byte(), machine24(), values) & required;
}

void FM_CameraStateProvider_order(void)
{
    __sync_synchronize();
}

/* On the UI task, after the hooked commit. The previous mode is the byte
 * stock rotated into +0x109, so a runtime install's first commit compares
 * with what stock showed before. */
void FM_CameraStateXp4_stored(unsigned int previous, unsigned int current)
{
    FM_CameraStateValues before = {0}, after = {0};
    unsigned int transition = machine24();
    unsigned int was = decode(previous, transition, &before), now = decode(current, transition, &after);
    if (was) FM_CameraState_seed(&before, was);
    FM_CameraState_publish(&after, now);
}
