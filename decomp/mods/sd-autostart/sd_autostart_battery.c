/* The battery check right before the first flash write: a camera that switches off during the write may not start again.
 * For the bodies whose stock battery state is located (README.md, "Battery check"); battery_none.c on the others.
 *
 * The state is the byte stock's UI task keeps for its own battery symbol and low-battery warnings. Only the states that
 * are known to have charge pass: a hot battery, one that stock cannot read, or an unknown value counts as low. */
#include "x70mod.h"
#include "sd_autostart.h"

enum { BATTERY_HALF = 3, BATTERY_MAINS = 10 };  /* 0 full to 3 half; 4 low, 5 nearly empty, 6 empty; 10 external power */
extern volatile unsigned char battery_level;

int SdAutostart_batteryLow(void)
{
    unsigned int level = battery_level;
    return level > BATTERY_HALF && level != BATTERY_MAINS;
}
