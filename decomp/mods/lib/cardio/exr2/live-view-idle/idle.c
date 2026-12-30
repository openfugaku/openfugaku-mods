/* Idle live view from stock's mode and the REC operation status. */
#include "../../include/fm_cardio_live_view.h"
#include "fm_native_state.h"

/* Status 4 and 5 are idle live view, 23 is the shooting menu. */
int FM_Cardio_liveViewIdle(int menu)
{
    unsigned int state = FM_NativeState_recOperation();
    return FM_NativeState_mode() == FM_NATIVE_STATE_REC &&
        (state == 4 || state == 5 || (menu && state == 23));
}
