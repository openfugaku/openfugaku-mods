/* Stock's mode byte and, where the target names it, the shooting controller's
 * state word (C_REC), read at the point of use. No store is hooked, so no
 * field is covered and no notice is published. */
#include "x70mod.h"
#include "../../include/target/fm_camera_state_provider.h"

extern volatile unsigned char ui_mode;

#ifdef XPP_CARDIO_UI_STATE
enum { FIELDS = FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_CONTROLLER_IDLE };
#else
enum { FIELDS = FM_CAMERA_STATE_MODE };
#endif

/* REC 3 (the shooting menu too), playback 4, SET-UP 5 from REC and 6 from
 * playback; 0 before the UI sets it. The controller's idle states are 4 and 5. */
static unsigned int read_stock(FM_CameraStateValues *values)
{
    switch (ui_mode) {
    case 0: return 0;
    case 3: values->mode = FM_CAMERA_STATE_REC; break;
    case 4: values->mode = FM_CAMERA_STATE_PLAYBACK; break;
    case 5: values->mode = FM_CAMERA_STATE_SETUP_FROM_REC; break;
    case 6: values->mode = FM_CAMERA_STATE_SETUP_FROM_PLAYBACK; break;
    default: values->mode = FM_CAMERA_STATE_OTHER; break;
    }
#ifdef XPP_CARDIO_UI_STATE
    {
        const unsigned int controller = *(const volatile unsigned short *)XPP_CARDIO_UI_STATE;
        values->controllerIdle = controller == 4 || controller == 5;
    }
#endif
    return FIELDS;
}

FM_CameraStateCapabilities FM_CameraStateProvider_capabilities(void)
{
    return (FM_CameraStateCapabilities){.readable = FIELDS, .guard = FIELDS};
}

unsigned int FM_CameraStateProvider_seed(FM_CameraStateValues *values)
{
    return read_stock(values);
}

unsigned int FM_CameraStateProvider_sample(unsigned int required, FM_CameraStateValues *values)
{
    return read_stock(values) & required;
}

void FM_CameraStateProvider_order(void) { __sync_synchronize(); }
