/* The keys of an X-Processor Pro body by role. lib/menu
 * runs lib/input's filter chain for stock's key events (lib/menu/xpp/input.c). */
#include "x70mod.h"
#include "../../include/fm_input_keys.h"

/* The target header's codes (its comments cite stock's key table). A body
 * with two command dials has the front one at KEY_CMDL and the rear one at
 * KEY_CMD2; a body with one has it at the thumb, at KEY_CMDL. */
static const unsigned short codes[FM_InputKey_COUNT] = {
#ifdef XPP_KEY_EXE_M
    [FM_InputKey_MENU_OK] = XPP_KEY_EXE_M,
    [FM_InputKey_UP] = XPP_KEY_UP,
    [FM_InputKey_RIGHT] = XPP_KEY_RIGHT,
    [FM_InputKey_DOWN] = XPP_KEY_DOWN,
    [FM_InputKey_LEFT] = XPP_KEY_LEFT,
#endif
#ifdef XPP_KEY_DISP_B
    [FM_InputKey_DISP_BACK] = XPP_KEY_DISP_B,
#endif
#ifdef XPP_KEY_K_PLAY
    [FM_InputKey_PLAY] = XPP_KEY_K_PLAY,
#endif
#ifdef XPP_KEY_K_Q
    [FM_InputKey_Q] = XPP_KEY_K_Q,
#endif
#ifdef XPP_KEY_S1
    [FM_InputKey_SHUTTER_HALF] = XPP_KEY_S1,
#endif
#ifdef XPP_KEY_S2
    [FM_InputKey_SHUTTER_FULL] = XPP_KEY_S2,
#endif
#ifdef XPP_KEY_CMD2_L
    [FM_InputKey_REAR_DIAL_LEFT] = XPP_KEY_CMD2_L,
    [FM_InputKey_REAR_DIAL_RIGHT] = XPP_KEY_CMD2_R,
    [FM_InputKey_FRONT_DIAL_LEFT] = XPP_KEY_CMD_LEFT,
    [FM_InputKey_FRONT_DIAL_RIGHT] = XPP_KEY_CMD_RIGHT,
#elif defined(XPP_KEY_CMD_LEFT)
    [FM_InputKey_REAR_DIAL_LEFT] = XPP_KEY_CMD_LEFT,
    [FM_InputKey_REAR_DIAL_RIGHT] = XPP_KEY_CMD_RIGHT,
#endif
};

enum FM_InputKey FM_Input_keyRole(unsigned int code)
{
    unsigned int key;
    for (key = FM_InputKey_NONE + 1; code && key < FM_InputKey_COUNT; ++key)
        if (codes[key] == code) return (enum FM_InputKey)key;
    return FM_InputKey_NONE;
}

unsigned int FM_Input_keyCode(enum FM_InputKey key)
{
    return key > FM_InputKey_NONE && key < FM_InputKey_COUNT ? codes[key] : 0;
}
