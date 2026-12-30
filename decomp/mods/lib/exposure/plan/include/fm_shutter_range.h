/* Shutter speeds as Tv in centi-EV: 100 x log2(1 / seconds). Larger is faster. */
#ifndef FM_SHUTTER_RANGE_H
#define FM_SHUTTER_RANGE_H

struct FM_ShutterRange { int slowest, fastest; };

#define FM_SHUTTER_ANY {-32768, 32767}

/* Narrow the range to slowest..fastest. The order of calls does not matter. */
void FM_Exposure_limitShutter(struct FM_ShutterRange *range, int slowest, int fastest);

/* Move the shutter into the range, and the gain (100 x log2) by the same
 * amount, as far as it stays within 0..gain_limit. The shutter holds when the
 * gain cannot follow, so the picture is darker or brighter then. When the ends
 * cross, slowest wins: a longer exposure breaks its caller's timing. Returns
 * the gain it could not give: above 0 darker, below 0 brighter, 0 in range. */
int FM_Exposure_holdShutter(const struct FM_ShutterRange *range, int gain_limit, short *tv, short *gain);

/* How far the nearest shutter in the range misses a scene that needs `need`
 * (Tv - gain, 100 x log2) with the gain in 0..gain_limit: above 0 too dark,
 * below 0 too bright, 0 when some shutter in the range fits. */
int FM_Exposure_shutterMiss(const struct FM_ShutterRange *range, int gain_limit, int need);

/* The aperture value of an f number x 100, in centi-EV: 297 at f/2.8. 0 for 0. */
int FM_Exposure_apertureValue(unsigned int f_number);

#endif
