/* A body whose stock battery state is not located yet: installs, removals and restores write without a battery check, as
 * before. */
#include "sd_autostart.h"

int SdAutostart_batteryLow(void) { return 0; }
