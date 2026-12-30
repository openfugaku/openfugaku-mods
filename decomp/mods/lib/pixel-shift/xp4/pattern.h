/* Where the sensor stands for each photo of a set, in counts of the stabilizer from its centre 0x8000: {vertical, horizontal}. Half a pixel is 30 to 31 counts. The computer program that
 * merges the photos knows this order. */
#ifndef PIXEL_SHIFT_PATTERN_H
#define PIXEL_SHIFT_PATTERN_H
#define PS_LIMIT 0x100                      /* no value outside of this ever goes to the stabilizer */
#define PS_SHOTS 20u
static const short ps_pattern[PS_SHOTS][2] = {
    {0, 0}, {30, 0}, {61, 0}, {61, -31}, {30, -31}, {0, -31}, {0, -63}, {0, -94}, {-30, -94}, {-30, -63},
    {-30, -31}, {-61, -31}, {-91, -31}, {-91, 0}, {-61, 0}, {-30, 0}, {-30, 31}, {-30, 63}, {0, 63}, {0, 31}
};
#endif
