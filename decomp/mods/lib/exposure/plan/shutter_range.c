#include "fm_shutter_range.h"

void FM_Exposure_limitShutter(struct FM_ShutterRange *range, int slowest, int fastest)
{
    if (slowest > range->slowest) range->slowest = slowest;
    if (fastest < range->fastest) range->fastest = fastest;
}

int FM_Exposure_holdShutter(const struct FM_ShutterRange *range, int gain_limit, short *tv, short *gain)
{
    int target = *tv, wanted, given;
    if (target > range->fastest) target = range->fastest;
    if (target < range->slowest) target = range->slowest;
    wanted = *gain + target - *tv;
    /* Stock may already be past a limit; never move it further out. */
    given = wanted;
    if (given > gain_limit && given > *gain) given = *gain > gain_limit ? *gain : gain_limit;
    if (given < 0 && given < *gain) given = *gain < 0 ? *gain : 0;
    *tv = target;
    *gain = given;
    return wanted - given;
}

int FM_Exposure_shutterMiss(const struct FM_ShutterRange *range, int gain_limit, int need)
{
    /* As in holdShutter, slowest wins when the ends cross. */
    int fastest = range->fastest < range->slowest ? range->slowest : range->fastest;
    if (range->slowest - need > gain_limit) return range->slowest - need - gain_limit;
    if (fastest - need < 0) return fastest - need;
    return 0;
}

int FM_Exposure_apertureValue(unsigned int f_number)
{
    unsigned int mantissa, log2 = 0, bit;
    if (!f_number) return 0;
    while (f_number >> (log2 + 1)) ++log2;
    mantissa = log2 > 15 ? f_number >> (log2 - 15) : f_number << (15 - log2); /* 1 to 2, x 2^15 */
    log2 <<= 8;
    for (bit = 128; bit; bit >>= 1) {
        mantissa = mantissa * mantissa >> 15;
        if (mantissa >= 2u << 15) {
            mantissa >>= 1;
            log2 |= bit;
        }
    }
    /* 200 x log2(f_number / 100) */
    return (int)(200 * log2 + 128) / 256 - 1329;
}
