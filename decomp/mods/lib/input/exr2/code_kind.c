/* What a filter code is on an EXR II body: its key codes are below the
 * notification line, with the states stock names among them
 * (gen_key_states.py); stock's operation notifications are from it on. The
 * roles of its keys and the codes of its buttons come from the same names. */
#include "../include/fm_input_keys.h"
#include "../include/target/fm_input_provider.h"
#include "input_key_states_target.h"

enum FM_InputCodeKind FM_Input_providerCodeKind(unsigned int code)
{
    unsigned int index;
    if (code >= FM_INPUT_KEY_NOTIFICATION_MIN) return FM_INPUT_CODE_OTHER;
    for (index = 0; index < sizeof fm_input_states / sizeof fm_input_states[0]; ++index)
        if (fm_input_states[index] == code) return FM_INPUT_CODE_STATE;
    return FM_INPUT_CODE_KEY;
}

enum FM_InputKey FM_Input_keyRole(unsigned int code)
{
    unsigned int key;
    for (key = FM_InputKey_NONE + 1; code && key < FM_InputKey_COUNT; ++key)
        if (fm_input_role_codes[key] == code) return (enum FM_InputKey)key;
    return FM_InputKey_NONE;
}

unsigned int FM_Input_buttonCode(enum FM_InputButton button)
{
    return (unsigned int)button < FM_InputButton_COUNT ? fm_input_button_codes[button] : 0;
}

unsigned int FM_Input_keyCode(enum FM_InputKey key)
{
    return key > FM_InputKey_NONE && key < FM_InputKey_COUNT ? fm_input_role_codes[key] : 0;
}
