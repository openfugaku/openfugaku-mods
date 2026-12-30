#ifndef FM_STILL_DRIVE_MODE_H
#define FM_STILL_DRIVE_MODE_H

#include <stdbool.h>
#include "fm_event.h"

struct x70_menu_item;

/* A feature that changes what STILL IMAGE does, as a drive mode of its own.
 * Choosing it sets stock's drive to STILL IMAGE and turns the feature on;
 * choosing any stock drive turns it off. */
struct FM_StillDriveMode {
    const char *name;                       /* its ON/OFF action's name without "_enabled" */
    const struct x70_menu_item *item;       /* the ON/OFF record: caption, setting, artwork */
    volatile int *enabled;                  /* the ON/OFF value; the feature reads it */
    int (*hidden)(void);                    /* nonzero: the feature is not offered */
    void (*chosen)(void);                   /* UI task: `enabled` followed the drive */
};

/* Subscribers register their mode, once, while the camera starts. */
FM_NOTICE_EVENT(FM_StillDriveModesCollect, FM_EVENT_PROVIDER_STARTUP, "", 0, 0);

/* Only from FM_StillDriveModesCollect. `mode` stays in use. 0, or -28: a card
 * has one such mode. */
int FM_StillDriveMode_register(const struct FM_StillDriveMode *mode);

/* What `enabled` is after the saved value was read. A body that chooses drives
 * with a dial answers whether the dial chooses the mode now. */
int FM_StillDriveMode_enabled(const struct FM_StillDriveMode *mode, int saved);

#endif
