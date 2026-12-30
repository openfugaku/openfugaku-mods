#ifndef X70_TRIGGER_H
#define X70_TRIGGER_H
/* A button owns its complete lifetime, even if its assignment changes.
 * CANCEL ends a press whose shooting context disappeared. Callbacks execute
 * on the UI task; the timer only posts the hold notification. */
enum x70_trigger_phase {
    X70_TRIGGER_PRESS,
    X70_TRIGGER_RELEASE,
    X70_TRIGGER_HOLD,
    X70_TRIGGER_CANCEL
};
#endif
