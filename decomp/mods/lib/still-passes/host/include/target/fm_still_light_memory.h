#ifndef FM_STILL_LIGHT_MEMORY_H
#define FM_STILL_LIGHT_MEMORY_H

#define FM_STILL_LIGHT_DISCS 0
#ifndef FM_STILL_LIGHT_GLOW
#define FM_STILL_LIGHT_GLOW 0
#endif
#define FM_STILL_LIGHT_MEMORY .storage = 0u
#define FM_STILL_LIGHT_ALSO(name, feature, latched) _Static_assert(1, #name)

#endif
