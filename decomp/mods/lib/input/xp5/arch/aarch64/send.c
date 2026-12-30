/* A whole key for stock, posted by a mod by its role or by its code: the
 * key's press and then its release, each as the UI message the key itself makes (its UI code, with
 * the release bit for the release, and the argument 0), sent to the UI
 * task's queue with stock's own sender (UI_EVENT_SEND, the sender lib/tasks
 * posts its functions with). Both messages reach the key filters like any
 * key's, in order, after every message already queued; whether stock gets
 * them is the filters' answer as for a pressed key. Run on the UI task: the
 * sender does not wait. The payload stock's key scanner adds to a key's
 * message is not sent (key-input.md: the key's code and argument are what
 * stock's state machines read); emulator runs show stock's menu opening on
 * such a press. */
#include <stdint.h>
#include "../../keys.h"
#include "../../../include/fm_input_keys.h"
#include "input_xp5_target.generated.h"

typedef int (*ui_event_send_fn)(uint32_t code, uint32_t argument);

int FM_Input_keyToStock(enum FM_InputKey key)
{
    return FM_Input_codeToStock(FM_Input_keyCode(key));
}

int FM_Input_codeToStock(unsigned int code)
{
    const ui_event_send_fn send = (ui_event_send_fn)(uintptr_t)INPUT_XP5_UI_EVENT_SEND;
    if (!code || !FM_InputXp5_isKey(code))
        return -22;
    if (send(code, 0))
        return -5;
    /* A refused release would leave stock a press without one: the queue
     * that just took the press has room for the next message unless the
     * camera side filled it in between, which is counted. */
    if (send(code | FM_INPUT_XP5_MESSAGE_RELEASE, 0)) {
        ++FM_InputXp5_state.half_keys;
        return -5;
    }
    ++FM_InputXp5_state.posted_keys;
    return 0;
}
