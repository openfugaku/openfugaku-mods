/* The minimum shutter speed Auto ISO picks when MIN. SHUTTER SPEED is AUTO: the
 * choices, and what each does to stock's two inputs. See README.md. */
#ifndef FM_AUTO_MIN_SHUTTER_H
#define FM_AUTO_MIN_SHUTTER_H

#include <stdint.h>

/* F is the 35 mm equivalent focal length in millimeters. */
enum FM_AutoMinShutterChoice {
    FM_AUTO_MIN_SHUTTER_STOCK,   /* 1/F, at most 1/500 s */
    FM_AUTO_MIN_SHUTTER_1F_4000, /* 1/F, at most 1/4000 s, as the ones below */
    FM_AUTO_MIN_SHUTTER_2F,      /* 1/(2F), one stop faster */
    FM_AUTO_MIN_SHUTTER_3F,
    FM_AUTO_MIN_SHUTTER_4F,
    FM_AUTO_MIN_SHUTTER_CHOICES
};

/* The focal length to hand to stock in place of its own, in the same unit. It stays
 * within a positive int32_t. STOCK and unknown choices return it as it is. */
uint32_t FM_AutoMinShutter_focalLength(int choice, uint32_t focalLength);

/* The fastest speed AUTO may ask for, in tenths of a stop above 1 s (90 is 1/500 s).
 * Never slower than stock's own. STOCK and unknown choices return stock's. */
int FM_AutoMinShutter_fastest(int choice, int stock);

#endif
