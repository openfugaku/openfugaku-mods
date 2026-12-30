#ifndef FM_FOCUS_TRACKING_H
#define FM_FOCUS_TRACKING_H

/* How continuous AF follows a subject: the three values each set of stock's
 * AF-C CUSTOM SETTINGS stands for. */
enum FM_FocusTrackingValue {
    /* How long focus stays at the last distance when the subject is lost or
     * something crosses it: 0 lets go at once, 4 holds longest. */
    FM_FOCUS_TRACKING_SENSITIVITY,
    /* How much the subject's speed changes: 0 steady, 2 sudden. */
    FM_FOCUS_TRACKING_SPEED,
    /* What a zone focuses on: 0 its center, 1 its center first and then where that
     * subject goes, 2 the nearest subject. */
    FM_FOCUS_TRACKING_ZONE,
    /* How many milliseconds focus stays at the last distance when everything the
     * camera sees is suddenly farther away. Stock's value is the time it computed
     * from the sensitivity; a shorter answer changes nothing. */
    FM_FOCUS_TRACKING_FARTHER,
    /* The same when the distances focus does not take go on in one direction, as
     * those of a subject that moves do. A longer answer changes nothing. */
    FM_FOCUS_TRACKING_MOVING
};

/* The value to use, given the one of the set in use. It runs on the camera's
 * autofocus tasks at every measurement of a still photo, so it neither waits nor
 * saves; movies keep stock's values. */
/* Only the native continuous-zone reader can opt into the temporary
 * profile. No point coordinates or lens commands cross this interface. */
typedef int FM_FocusTrackingFn(enum FM_FocusTrackingValue value, int stock, int zone_held);

/* One feature at a time; 0 leaves every value to stock. */
void FM_Focus_setTracking(FM_FocusTrackingFn *tracking);

#endif
