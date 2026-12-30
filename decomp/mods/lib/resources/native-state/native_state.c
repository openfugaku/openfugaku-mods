#include "fm_native_state.h"
#include "native_state_target.h"

#ifdef FUJIMOD_NATIVE_CREC_INDEX
extern volatile unsigned short ui_current_operation_status[];

int FM_NativeState_mode(void)
{
    const int mode = *(const volatile int *)FUJIMOD_NATIVE_MODE_ADDRESS;
#ifdef FUJIMOD_NATIVE_REC_MODE
    return mode ? mode - (int)FUJIMOD_NATIVE_REC_MODE + FM_NATIVE_STATE_REC : 0;
#else
    return mode;
#endif
}
unsigned int FM_NativeState_recOperation(void)
{
    return ui_current_operation_status[FUJIMOD_NATIVE_CREC_INDEX];
}

#ifdef FUJIMOD_NATIVE_REC_IDLE
int FM_NativeState_recIdle(void)
{
    const unsigned int status = FM_NativeState_recOperation();
    return FM_NativeState_mode() == FM_NATIVE_STATE_REC && FUJIMOD_NATIVE_REC_IDLE(status);
}
#endif
#endif
