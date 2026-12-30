#ifndef FM_BURST_SETTINGS_H
#define FM_BURST_SETTINGS_H

#include "fm_event.h"
#include <stdbool.h>

/* Lend the settings a burst of single JPEGs needs (IMAGE QUALITY FINE,
 * SHUTTER TYPE ELECTRONIC, DRIVE CONTINUOUS at its low rate) and give the
 * owner's back. While they are lent stock saves the owner's values, so a
 * start without FujiMod uses them. A setting the owner changes meanwhile is
 * theirs and stays. UI task. */
struct FM_BurstLoan {
    unsigned int valid, drive, leaf, key, advanced;
    unsigned int user[5]; /* quality, RAW, rate, shutter type, drive */
};
extern struct FM_BurstLoan FM_BurstSettings_loan;
bool FM_BurstSettings_supported(void);
bool FM_BurstSettings_lent(void);
int FM_BurstSettings_borrow(void);
/* apply, if any, selects the stock DRIVE mode that ends the loan. */
typedef void (*FM_BurstSettingsApply)(const void *context, unsigned int key);
void FM_BurstSettings_giveBack(FM_BurstSettingsApply apply, const void *context, unsigned int key);
/* An apply for a DRIVE mode stock has already selected. */
void FM_BurstSettings_driveChosen(const void *context, unsigned int key);

/* Hand the camera the settings in effect. FM_SettingsPublishRequested gives
 * the request's token before this returns, FM_SettingsPublished follows when
 * the camera has taken any such request. */
int FM_BurstSettings_publish(void);
/* Start reporting completions, once the screen is on; 0 when it has. */
int FM_BurstSettings_ready(void);
struct FM_SettingsPublishRequested { unsigned int token; int status; };
FM_EVENT(FM_SettingsPublishRequested, FM_EVENT_TASK, "UI task", 0, 0);
struct FM_SettingsPublished { unsigned int token; };
FM_EVENT(FM_SettingsPublished, FM_EVENT_TASK, "UI task", 0, 0);
/* RESET has stored stock's shooting settings, the lent ones too. */
FM_NOTICE_EVENT(FM_ShootingSettingsReset, FM_EVENT_TASK, "UI task", 0, 0);

/* A count that advances with every setting stock applies, and a call after
 * each, on the UI task. */
unsigned int FM_BurstSettings_changes(void);
int FM_BurstSettings_observeChanges(void (*changed)(unsigned int count));

#endif
