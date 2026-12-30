#ifndef FM_EXPOSURE_AUTO_ISO_H
#define FM_EXPOSURE_AUTO_ISO_H

#include <stdbool.h>

/* The limits auto ISO works with, supplied in place of the owner's saved AUTO3.
 * No setting is written: the owner's AUTO3 is back once they are withdrawn.
 * Provisional: X-Processor Pro answers. */
struct FM_AutoIsoLimits {
    unsigned int base;              /* DEFAULT SENSITIVITY, ISO */
    unsigned int maximum;           /* MAX. SENSITIVITY, ISO */
    unsigned int slowest_shutter;   /* MIN. SHUTTER SPEED, 1/n s; 0 keeps the owner's */
};

/* The camera's own lists have this maximum and this shutter speed. A base they
 * lack is not refused: the owner's stays. */
bool FM_Exposure_offersAutoIso(const struct FM_AutoIsoLimits *limits);

/* Supply `limits` while AUTO3 is the selected ISO, or withdraw them with null.
 * False, and nothing supplied, when the camera does not offer them. Stock keeps
 * what it computed before: call FM_Exposure_refreshAutoIso after a change, never
 * inside a shot. */
bool FM_Exposure_supplyAutoIso(const struct FM_AutoIsoLimits *limits);

/* Limits are supplied and AUTO3 is the selected ISO, so they are in effect. */
bool FM_Exposure_autoIsoSupplied(void);

/* UI task. Stock computes its exposure inputs again from the limits in effect. */
void FM_Exposure_refreshAutoIso(void);

#endif
