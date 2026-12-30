#ifndef FM_FOCUS_DRIVE_EVENTS_H
#define FM_FOCUS_DRIVE_EVENTS_H

#include <stdint.h>

#include "fm_event.h"

/* Autofocus sends a focus drive request to the lens: emitted before the request
 * goes out, on the task that sends it (the AF task). Positions are in the
 * lens's own units. */
struct FM_FocusDriveSent {
    int stop;               /* 1: the drive that ends a contrast scan */
    int positioned;         /* 1: a move to target; 0: a contrast scan toward target */
    unsigned int speed;     /* the request's speed field (0x7fff for a stop drive) */
    int target;
    unsigned int options;   /* the request's option bytes 2..5, little-endian */
};
FM_EVENT(FM_FocusDriveSent, FM_EVENT_TASK, "AF task", 0, 0);

/* The body read the focus position after the lens completed a drive: emitted
 * after the read, on the lens task. */
struct FM_FocusPositionRead {
    unsigned int message;   /* the lens task message that completed */
    int after_result;       /* 1: the completion carried a drive result */
    unsigned int status;    /* 0: read; otherwise the lens was busy or the read failed */
    int position;           /* the body's focus position after the read */
    int reply;              /* the lens's raw reply (-0x8000: failed) */
};
FM_EVENT(FM_FocusPositionRead, FM_EVENT_TASK, "lens task", 0, 0);

/* For a generation's drive-events implementation. FM_Focus_driveSent emits
 * FM_FocusDriveSent for the 14-byte lens drive request about to go out: u16
 * speed at +0, u8 positioned at +2, option bytes +2..+5, s16 target at +10.
 * FM_Focus_positionRead emits FM_FocusPositionRead after a completion's read. */
void FM_Focus_driveSent(int stop, const uint16_t *request);
void FM_Focus_positionRead(unsigned int message, int after_result, unsigned int status,
                           int position, int reply);

#endif
