/* The mode over lib/drive-modes: the dial's BKT positions and DRIVE DIAL choose
 * it, and the card's settings are not written as the dial turns. */
#include "x70mod.h"
#include "x70_menu.h"
#include "fm_capture_sequence.h"
#include "fm_work.h"
#include "../include/fm_still_drive_mode.h"
#include "fm_bkt_modes.h"

FM_NOTICE_EVENT_DEFINE(FM_StillDriveModesCollect);

static const struct FM_StillDriveMode *offered;
static volatile int entered;

/* Chosen in the menu, the mode is entered before stock leaves the bracket for
 * the single-frame drive: tell the feature once stock has it. UI task. */
static void settle(void);
static void post_settle(void) { (void)x70_menu_post(settle); }
FM_WORK_DEFINE(settle_work, post_settle, FM_PHASE_OVERLAYS);
static void settle(void)
{
    if (entered && !FM_CaptureSequence_isSingleFrame()) (void)FM_Work_scheduleAfter(&settle_work, 100);
    else offered->chosen();
}

static void follow(int on)
{
    entered = on;
    FM_Work_cancel(&settle_work);
    *offered->enabled = on && !offered->hidden();
    settle();
}
static void enter(void) { follow(1); }
static void leave(void) { follow(0); }

int FM_StillDriveMode_register(const struct FM_StillDriveMode *mode)
{
    int status;
    if (offered) return -28;
    offered = mode;
    status = FM_BktMode_registerSingleFrame(mode->name, enter, leave);
    if (status) offered = 0;
    return status;
}

int FM_StillDriveMode_enabled(const struct FM_StillDriveMode *mode, int saved)
{
    (void)saved;
    return entered && !mode->hidden();
}

static void collect(void) { FM_StillDriveModesCollect_emit(); }
FM_ON(FM_BktModesCollect, collect);
