/* Where BOOT SETUP's one read of the stage-1 blocks runs, bound at link time:
 * worker.c on bodies with lib/net-worker, timer.c on the others. */
#ifndef FM_SETUP_READ_BOOT_H
#define FM_SETUP_READ_BOOT_H

#include "fm_work.h"

/* Reads the boot setup and publishes it: FM_NAND_BUSY when the block buffer is taken. May wait; not for the UI task. */
int FM_Setup__readBoot(void);
/* Runs that read on the mod worker, or `work`, which retries it, on the timer task. */
void FM_Setup__scheduleBootRead(const FM_Work *work);

#endif
