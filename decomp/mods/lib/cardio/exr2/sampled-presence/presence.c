/* Presence from the device context: -1 while no SD card is selected. Every
 * closed storage is a new medium. */
#include "../../include/fm_cardio_provider.h"
#include "../include/fm_cardio_exr2.h"

int FM_CardioProvider_present(void)
{
    const volatile int *device = FM_CARDIO_EXR2_CONTEXT;
    return device != 0 && device[FM_CARDIO_EXR2_PRESENCE] != -1;
}

int FM_CardioProvider_reportsRemovals(void) { return 0; }

FM_CardState FM_cardState(void) { return FM_CardioQueue_sampledState(); }

int FM_CardioProvider_inspects(const struct FM_CardioJob *job) { (void)job; return 0; }

void FM_CardioProvider_watchFolder(struct FM_CardioFolder *folder) { (void)folder; }
