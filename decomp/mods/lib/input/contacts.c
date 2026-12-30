#include "fm_input_contacts.h"

enum { ACCEPT_CONTACT, WAIT_FOR_LIFT, WAIT_FOR_NEW_CONTACT };

void FM_Input_contactReset(struct FM_InputContactState *state)
{
    *state = (struct FM_InputContactState){0};
}

unsigned int FM_Input_contactLost(struct FM_InputContactState *state,
                                  struct FM_InputTouch output[1])
{
    unsigned int count = state->tracking;
    output[0] = state->last;
    output[0].phase = FM_INPUT_TOUCH_CANCEL;
    state->tracking = 0;
    state->suppress = WAIT_FOR_NEW_CONTACT;
    return count;
}

unsigned int FM_Input_contactReport(struct FM_InputContactState *state,
    unsigned int contacts, unsigned int kind, unsigned int identity,
    const struct FM_InputTouch *reported, struct FM_InputTouch output[2])
{
    unsigned int count = 0;
    struct FM_InputTouch point = *reported;
    point.identity = identity;
    kind &= 15u;
    if (!contacts) {
        if (state->tracking) {
            output[0] = point;
            /* Camera lifts zero both coordinates, including TAP. Flick/Swipe
             * also retain stale decoded contact fields in the stock task. */
            output[0].x = state->last.x;
            output[0].y = state->last.y;
            output[0].phase = FM_INPUT_TOUCH_UP;
            output[0].identity = state->identity;
            count = 1;
        }
        state->tracking = state->suppress = 0;
        return count;
    }
    if (contacts > 1) {
        count = FM_Input_contactLost(state, output);
        if (count) {
            output[0].milliseconds = point.milliseconds;
            output[0].timestamp = point.timestamp;
            output[0].timestamp_status = point.timestamp_status;
        }
        state->suppress = WAIT_FOR_LIFT;
        return count;
    }
    if (state->suppress == WAIT_FOR_LIFT ||
        (state->suppress == WAIT_FOR_NEW_CONTACT && identity == state->identity) ||
        kind == 4u || kind == 10u) return 0;
    state->suppress = ACCEPT_CONTACT;
    if (state->tracking && identity != state->identity) {
        output[count] = point;
        output[count].x = state->last.x;
        output[count].y = state->last.y;
        output[count].identity = state->identity;
        output[count].stock_held = state->last.stock_held;
        output[count++].phase = FM_INPUT_TOUCH_CANCEL;
        state->tracking = 0;
    }
    output[count] = point;
    output[count++].phase = state->tracking ? FM_INPUT_TOUCH_MOVE : FM_INPUT_TOUCH_DOWN;
    state->last = point;
    state->identity = identity;
    state->tracking = 1;
    return count;
}
