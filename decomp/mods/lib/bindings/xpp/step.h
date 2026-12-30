#ifndef FUJIMOD_XPP_BINDING_STEP_H
#define FUJIMOD_XPP_BINDING_STEP_H

/* Which value a press or a turn selects next, of `count` in list order. */
enum xpp_step_input {
    XPP_STEP_TURN, /* a dial turns back, so a list in numeric order stops at its ends */
    XPP_STEP_PRESS /* a button only goes forward, so every list starts again */
};

/* `current` is -1 when the setting holds no listed value. Returns -1 to stay. */
static inline int xpp_binding_step(int current, int count, int direction, int numeric,
                                   enum xpp_step_input input)
{
    if (count <= 0 || !direction) return -1;
    if (current < 0) return direction > 0 ? 0 : count - 1;
    const int next = current + direction;
    if (next >= 0 && next < count) return next;
    if (numeric && input == XPP_STEP_TURN) return -1;
    return next < 0 ? count - 1 : 0;
}

#endif
