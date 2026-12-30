/* X-Processor 5 camera-state provider. ui_frame_mode is a rotation of
 * 32-bit words: current, previous, the one before, and pending at +0xc.
 * ui_commit_pending_frame_mode moves each word one place and publishes
 * pending into current with one store, the hooked site (NOTES.md).
 *
 * Only the mode is qualified. No XP5 record transition halfword is located,
 * so REC transition idle is unknown in REC and false outside it. A second,
 * unhooked writer stores the mode without the rotation, so the mode has
 * commit notices but no claim of complete edge coverage. */
#include "x70mod.h"
#include "camera_state_xp5_target.generated.h"
#include "fm_event.h"
#include <string.h>
#include "../../../include/target/fm_camera_state_provider.h"

extern volatile unsigned int ui_frame_mode[];
extern void FM_CameraStateXp5_publish(void);

/* The publish thunk resumes at the stock instruction after the store. */
const unsigned long FM_CameraStateXp5_resume = CAMERA_STATE_XP5_CAMERA_MODE_PUBLISH_SITE + 4;

FM_HOOK_INSN(CAMERA_STATE_XP5_CAMERA_MODE_PUBLISH_SITE, FM_CameraStateXp5_publish,
              CAMERA_STATE_XP5_CAMERA_MODE_PUBLISH_WORD);

/* The XP5 ui_modes facts: REC 3 (the shooting menu and movie standby too),
 * playback 4, SET-UP 5 from REC and 6 from playback. 0 is the word before
 * the UI publishes its first mode. */
static unsigned int decode(unsigned int stock, FM_CameraStateValues *values)
{
    switch (stock) {
    case 0: return 0;
    case 3: values->mode = FM_CAMERA_STATE_REC; break;
    case 4: values->mode = FM_CAMERA_STATE_PLAYBACK; break;
    case 5: values->mode = FM_CAMERA_STATE_SETUP_FROM_REC; break;
    case 6: values->mode = FM_CAMERA_STATE_SETUP_FROM_PLAYBACK; break;
    default: values->mode = FM_CAMERA_STATE_OTHER; break;
    }
    if (values->mode == FM_CAMERA_STATE_REC) return FM_CAMERA_STATE_MODE;
    values->recIdle = 0;
    return FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE;
}

FM_CameraStateCapabilities FM_CameraStateProvider_capabilities(void)
{
    FM_CameraStateCapabilities caps = {0};
    caps.readable = FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE;
    caps.guard = FM_CAMERA_STATE_MODE;
    return caps;
}

unsigned int FM_CameraStateProvider_seed(FM_CameraStateValues *values)
{
    return decode(ui_frame_mode[0], values);
}

unsigned int FM_CameraStateProvider_sample(unsigned int required, FM_CameraStateValues *values)
{
    return decode(ui_frame_mode[0], values) & required;
}

void FM_CameraStateProvider_order(void)
{
    __asm__ volatile("dmb ish" ::: "memory");
}

/* On the UI task, after the hooked store. A runtime install takes stock's
 * previous mode as its baseline, so the first store after it compares with
 * what stock showed before. */
void FM_CameraStateXp5_stored(unsigned int previous, unsigned int current)
{
    FM_CameraStateValues before = {0}, after = {0};
    unsigned int was = decode(previous, &before), now = decode(current, &after);
    if (was) FM_CameraState_seed(&before, was);
    FM_CameraState_publish(&after, now);
}
