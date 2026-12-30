/* The SD card's close waits for saves that were asked for before the camera went off or to sleep
 * (../README.md, Power-off hold). cardio/exr2/close-hold does it where stock's close request is located;
 * elsewhere stock closes the SD card at once. */
#ifndef FM_SD_CARD_HOLD_H
#define FM_SD_CARD_HOLD_H

#include "fm_event.h"

/* One save, from the moment it is asked for until its result is known. A job in flight holds the close
 * without a ticket; a ticket covers the time before the first job and between two jobs of one save.
 * Static, zero before its first use, one owner. */
struct FM_SdCardTicket {
    volatile int open;
};

/* 1: the close waits until the ticket is closed (also when it is already open). 0: the hold has begun,
 * this save comes too late. Any task. */
int FM_SdCardTicket_open(struct FM_SdCardTicket *ticket);
void FM_SdCardTicket_close(struct FM_SdCardTicket *ticket);

/* 1 while stock's close waits: a save in progress goes on at once, without waiting for an idle camera,
 * and nothing else starts. */
int FM_SdCardHold_active(void);

/* Stock is about to close the SD card. The last moment to open a ticket. Emitted on stock's system
 * task, which must not be blocked: a handler opens its ticket and schedules its work. */
FM_NOTICE_EVENT(FM_SdCardClosing, FM_EVENT_TASK, "stock system task", FM_EVENT_MAY_SCHEDULE, 0);

/* Defined only by cardio/exr2/close-hold: a mod that needs it calls this once, so it does not link elsewhere. */
void FM_SdCardHold_required(void);

#endif
