#ifndef FM_DRIVE_OFFER_H
#define FM_DRIVE_OFFER_H

#include <stdint.h>

/* Offer the options of a declared action, past its first (OFF), as a mode of
 * stock's DRIVE, where a body's DRIVE takes modes of a mod's own. One offer;
 * it stays. */
struct FM_DriveOffer {
    const char *action;             /* its name; its menu row has the same */
    const char *label;
    const char *const *labels;      /* one per option past OFF */
    const char *const *names;       /* what saved DRIVE choices know them by */
    unsigned int count;
    int (*selected)(void);
    void (*stock_chosen)(void);     /* a stock mode was chosen instead */
    /* Leave the mode, then call apply(context, key) on the UI task, which
     * chooses the stock mode. */
    int (*leave)(void (*apply)(const void *, unsigned int), const void *context, unsigned int key);
};
/* 0, or negative when this body's DRIVE takes none. */
int FM_DriveOffer_add(const struct FM_DriveOffer *offer);
/* Counts the stock modes chosen in the DRIVE screen. */
unsigned int FM_DriveOffer_commits(void);
/* UI task: open the action's picker over the shooting display. */
int FM_DriveOffer_openPicker(void);
/* The action's menu artwork, 0 when it has none. */
uint32_t FM_DriveOffer_icon(void);

#endif
