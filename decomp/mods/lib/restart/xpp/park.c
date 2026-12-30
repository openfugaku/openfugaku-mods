#include "../include/fm_camera_restart.h"

/* XPP has no cold-restart implementation yet. This fail-stop implementation
 * performs no stores or ROM calls. An interrupt may wake WFI; keep parking.
 * Recovery requires a power cycle with the SD card removed. */
__attribute__((noreturn)) void fm_camera_restart(void)
{
    for (;;)
        __asm__ volatile("wfi" ::: "memory");
}
