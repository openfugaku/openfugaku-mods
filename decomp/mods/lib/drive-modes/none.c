/* A body whose stock DRIVE screen takes no extra modes: registration
 * refuses, and the screen stays stock's. A body's implementation overrides these. */
#include "x70_drive_modes.h"

__attribute__((weak)) int x70_drive_mode_register(const struct x70_drive_mode *mode)
{
    (void)mode;
    return -95;
}

__attribute__((weak)) void x70_drive_mode_unregister(const struct x70_drive_mode *mode) { (void)mode; }
