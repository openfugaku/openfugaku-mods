/* Start the first settings read once boot reaches the background. */
#define FM_SETTINGS_PART
#include "../include/x70_settings.h"
#include "fm_event.h"
#include "fm_boot_files.h" /* its owner releases the boot loader's copy of SETTINGS.JSN at this event */

static void background(void)
{
    x70_settings_boot_done();
}

FM_ON(FM_BootBackground, background);
