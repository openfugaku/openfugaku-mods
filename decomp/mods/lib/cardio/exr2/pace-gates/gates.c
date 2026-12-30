/* The boot pump's gates, read through stock names every EXR II target has
 * (../../pace). Camera-state and power are to answer them. */
#include "../../include/fm_cardio_pace_gates.h"
#include "x70mod.h"
#include "cardio_exr2_pace_gates_target.generated.h"
#include "ui/dispatch/record_transition_state.h"
#include "ui/core/ui_core_frame_state.h"

extern unsigned char frame_policy[];
#define MODE_SHUTDOWN 0xe
#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))

int FM_CardioPace_poweringOff(void)
{
    return *(volatile unsigned int *)(frame_policy + CARDIO_EXR2_PACE_GATES_CAMERA_MODE_OFFSET) == MODE_SHUTDOWN;
}

/* The menu tree cursor is active while any stock menu, Q/Fn picker or
 * lib/menu custom screen is open (lib/menu reads the same word). */
int FM_CardioPace_menuOpen(void)
{
    return READ(menu_cursor.active_1368) != 0;
}

int ui_send_event(unsigned int key, int arg);
int FM_CardioPace_sendKey(unsigned int code)
{
    return ui_send_event(code, 0);
}
