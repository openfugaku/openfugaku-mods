/* The shooting controller's state, ui_current_operation_status[C_REC]: 4 and
 * 5 are its idle states. */
#include "x70mod.h"
#include "../include/fm_camera_state_exr2_controller.h"

#define C_REC 70
extern volatile unsigned short ui_current_operation_status[];

static void answer(const struct FM_CameraStateExr2ControllerAsked *asked)
{
    const unsigned int state = ui_current_operation_status[C_REC];
    *asked->known = 1;
    *asked->idle = state == 4 || state == 5;
}
FM_ON(FM_CameraStateExr2ControllerAsked, answer);
