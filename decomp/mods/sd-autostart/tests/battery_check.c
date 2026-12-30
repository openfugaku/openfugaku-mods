/* Host check of the battery check's verdict for each of stock's battery states (sd_autostart_battery.c). */
#include <stdio.h>
#include "sd_autostart.h"

volatile unsigned char battery_level;

int main(void)
{
    int failures = 0;
    for (unsigned int level = 0; level < 256; level++) {
        int low = !(level <= 3 || level == 10);         /* full to half, or external power */
        battery_level = (unsigned char)level;
        if (SdAutostart_batteryLow() != low) { printf("level %u: expected %d\n", level, low); failures++; }
    }
    return failures != 0;
}
