#ifndef FM_STILL_LIGHT_MEMORY_H
#define FM_STILL_LIGHT_MEMORY_H

/* A picture whose large workspace is refused is offered to the same pass once
 * more with a smaller one. */
#include "../../../include/fm_still_feature.h"
extern const FM_StillPass FM_StillLightFallbackPass;
#define FM_STILL_LIGHT_DISCS 1
#define FM_STILL_LIGHT_GLOW 0
#define FM_STILL_LIGHT_MEMORY .storage = 0u
#define FM_STILL_LIGHT_ALSO(name, feature, latched) \
    FM_STILL_PASS(name##_small, feature, FM_LOOK_LIGHT_FALLBACK, .pass = &FM_StillLightFallbackPass, \
                  .latch = (latched))

#endif
