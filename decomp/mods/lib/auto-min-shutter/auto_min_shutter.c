#include "fm_auto_min_shutter.h"

#define FASTEST_4000 120 /* 1/4096 s, shown as 1/4000 */
#define LARGEST 0x7fffffffu

uint32_t FM_AutoMinShutter_focalLength(int choice, uint32_t focalLength)
{
    if (choice < FM_AUTO_MIN_SHUTTER_2F || choice >= FM_AUTO_MIN_SHUTTER_CHOICES)
        return focalLength;
    const uint32_t factor = (uint32_t)(choice - FM_AUTO_MIN_SHUTTER_1F_4000 + 1);
    return focalLength > LARGEST / factor ? LARGEST : focalLength * factor;
}

int FM_AutoMinShutter_fastest(int choice, int stock)
{
    if (choice <= FM_AUTO_MIN_SHUTTER_STOCK || choice >= FM_AUTO_MIN_SHUTTER_CHOICES)
        return stock;
    return stock > FASTEST_4000 ? stock : FASTEST_4000;
}
