/* X-Processor Pro camera-state provider. ui_mode is one byte and machine
 * 24's record transition halfword is ui_record_transition; the target
 * ledger selects both and every post-store site (NOTES.md). hooks.S runs
 * FM_CameraStateXpp_stored after each located store, with the store itself
 * left in stock code. */
#include "x70mod.h"
#include "fm_event.h"
#include "../../../include/target/fm_camera_state_provider.h"

extern volatile unsigned char ui_mode;
extern volatile unsigned short ui_record_transition;
extern unsigned int dispatch_current_task(void);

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

FM_CameraStateCapabilities FM_CameraStateProvider_capabilities(void)
{
    FM_CameraStateCapabilities caps = {0};
    caps.readable = FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE;
    caps.covered = FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE;
    caps.guard = FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE;
    return caps;
}

unsigned int FM_CameraStateProvider_seed(FM_CameraStateValues *values)
{
    return decode(ui_mode, ui_record_transition, values);
}

unsigned int FM_CameraStateProvider_sample(unsigned int required, FM_CameraStateValues *values)
{
    return decode(ui_mode, ui_record_transition, values) & required;
}

void FM_CameraStateProvider_order(void)
{
    __sync_synchronize();
}

/* After each located store. Outside the normal UI modes, including boot and
 * JIG, and off the UI task, nothing is published. The sites run after the
 * store, so a runtime install has no earlier value for a baseline: its first
 * normal observation publishes revision 1. */
void FM_CameraStateXpp_stored(void)
{
    FM_CameraStateValues values = {0};
    unsigned int mode = ui_mode, valid;
    if (mode < 3 || mode > 6) return;
    if (dispatch_current_task() != FM_CAMERA_UI_TASK) return;
    valid = decode(mode, ui_record_transition, &values);
    FM_CameraState_publish(&values, valid);
}
