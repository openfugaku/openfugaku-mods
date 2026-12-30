#ifndef FM_CAMERA_STATE_EXR2_CONTROLLER_H
#define FM_CAMERA_STATE_EXR2_CONTROLLER_H

#include "fm_event.h"

/* The shooting controller's idle state, answered where a body has it located
 * (exr2/controller). */
struct FM_CameraStateExr2ControllerAsked { int *known, *idle; };
FM_EVENT(FM_CameraStateExr2ControllerAsked, FM_EVENT_TASK, "none", 0, 0);

#endif
