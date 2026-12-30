#ifndef FM_CONTROL_HOLD_H
#define FM_CONTROL_HOLD_H

#include "../../resources/include/x70_trigger.h"

/* What a button does with an action besides running it: a mod whose action
 * tells a tap from a hold registers the whole press here. The gesture belongs
 * to the button the action is assigned to (a control or an Fn button); the
 * action itself stays one operation, which a dial or a menu row runs. */
struct FM_ControlHold {
    const char *action; /* the action's saved name */
    /* Every phase of a press, on the UI task. PRESS comes first, HOLD once
     * the button has been down for the hold time, RELEASE at the end. CANCEL
     * replaces the rest when the shooting display goes away. A press of a
     * disabled action is taken and reports nothing. */
    void (*phase)(enum x70_trigger_phase phase, unsigned int key);
    /* Optional. 0 at a press leaves that press to stock where the button has
     * a stock function (X-Processor Pro and 4). */
    int (*claims)(void);
    struct FM_ControlHold *next;
};

/* Register once while starting, before the shooting display runs; hold stays
 * the caller's. */
void FM_ControlHold_register(struct FM_ControlHold *hold);
/* The longest time between two taps that count as one double tap. */
unsigned int FM_ControlHold_doubleTapMs(void);

#endif
