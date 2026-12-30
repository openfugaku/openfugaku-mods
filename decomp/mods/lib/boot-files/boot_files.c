/* The resident range is reused once the boot is in the background. */
#include "fm_boot_files.h"
#include "fm_event.h"

extern void x70_settings_boot_done(void) __attribute__((weak));

static void release(void)
{
    if (x70_settings_boot_done)
        x70_settings_boot_done();
    fm_boot_files_directory = 0;
}

FM_ON(FM_BootBackground, release);
