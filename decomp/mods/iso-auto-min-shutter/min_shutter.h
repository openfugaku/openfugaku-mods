#ifndef FM_MIN_SHUTTER_H
#define FM_MIN_SHUTTER_H

/* Tv x 100 for a focal length in mm: trunc(100 * log2(1.5 * f)) (X-T3
 * 0x11aa364, 0x11a99d8), clamped to the X-E2S list, 1/4 to 1/500. */
int FM_minShutterAutoTv100(unsigned int focal_mm);

#endif
