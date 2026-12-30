#ifndef FM_STILL_CLARITY_H
#define FM_STILL_CLARITY_H

#include "fm_still_feature.h"

/* CLARITY's pass, which each generation still traverses in its own way: the
 * whole-picture analysis runs on two cores on EXR II and in time slices on
 * X-Processor Pro and 4. The feature declares it:
 *     FM_STILL_CLARITY(FM_FEATURE_KEY);
 * and supplies its effective setting for a shot; 0 leaves the picture alone. */
typedef int (*FM_StillClarityValue)(FM_StillOrigin origin);

extern const FM_StillPass FM_StillClarityPass;
const void *FM_StillClarityLatch(const FM_StillShot *);
const void *FM_StillClaritySubmitted(void);
int FM_StillClarityWanted(void);

#define FM_STILL_CLARITY(feature) \
    FM_STILL_PASS(clarity, feature, FM_LOOK_LOCAL_CONTRAST, .pass = &FM_StillClarityPass, \
                  .latch = FM_StillClarityLatch, .submitted = FM_StillClaritySubmitted, \
                  .wanted = FM_StillClarityWanted, .storage = FM_STILL_CLARITY_STORAGE)

/* Startup only: where the setting comes from. */
void FM_StillClarityUse(uint32_t owner, FM_StillClarityValue value);

/* Notify a provider when a setting change can alter its resident workspace. */
void FM_StillClarityChanged(void);
int FM_StillClarityExifValue(int current, int raw);

#endif
